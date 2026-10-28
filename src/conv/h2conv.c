/* h2conv -- converts the user's own Heroes of Might and Magic II data into the
 * Amiga planar formats. Builds on the host and on AmigaOS (it becomes the installer's tool).
 *
 * usage: h2conv [-s] <game dir> <out dir> [map file]
 *   -s  also build the sprite version of the right-hand panel (sprpanel.bin): 16 palette
 *       entries are then kept free for its colours
 *   <game dir> holds DATA/HEROES2.AGG (+ optional DATA/HEROES2X.AGG) and, optionally,
 *   HEROES2.EXE, from which the original shadow (darkening) table is taken.
 *
 * Writes to <out dir>:
 *   pal.bin      256 x RGB8 -- the 128 + 128 shadow palette (see quant.h)
 *   remap.bin    256 bytes  -- original palette index -> new index
 * and with a map:
 *   tiles.bin    the terrain tiles (and flipped variants) the map uses, interleaved planar
 *   sprites.bin  the object sprites the map uses: interleaved planar image + mask + shadow
 *   scene.bin    the map's tiles and their draw lists referencing the two banks above
 *   anims.bin    animated sprites: "H2AN", u16 count, then per entry u16 base sprite id,
 *                u16 frame count n, n x u16 frame sprite ids. A part whose sprite is an
 *                entry's base is drawn, then overlaid with frame (tick mod n); the map
 *                animation ticks every 250 ms, as in the original.
 *   ref-orig.ppm / ref-quant.ppm   host reference renders of the whole map
 *   panel.bin / mini.bin   the interface panels (see ui.h), with .ppm previews
 *   font.bin     the game fonts for the engine's text drawing (see font.h)
 *   fog.bin      the fog of war cells (see banks.h)
 *   battle banks <ICN>.obj and <monster ICN>.mon (see battledef.h)
 *   town banks <ICN>.obj: the castle screen (see town.h)
 *   menu banks <ICN>.obj and menu.bin: the front end (see menu.h)
 *   hero banks <ICN>.obj: the hero screen, the meeting, the monster info (see hero.h)
 *   adventure banks <ICN>.obj and tan.bin: the view world, the puzzle, the adventure options
 *                (see adventure.h)
 *   video/<NAME>.cdxl  the videos (see video.h): -step video converts all of them (the
 *                campaigns' not), -step video:NAME one (a campaign's too); -anim <drawer> is a
 *                second drawer to look for them in (the game CD), -vfps N drops frames down to
 *                N per second
 * All multi-byte values in the .bin files are big-endian. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adventure.h"
#include "agg.h"
#include "banks.h"
#include "battle.h"
#include "icn.h"
#include "hero.h"
#include "io.h"
#include "menu.h"
#include "mp2.h"
#include "planar.h"
#include "quant.h"
#include "town.h"
#include "../common/layout.h"
#include "ui.h"
#include "video.h"

#include <sys/stat.h>
#include "../common/version.h"

H2_VERSTAG("h2conv");

#define TILE 32

static Agg agg_main, agg_x;
static Agg *aggs[2];
static int naggs;
static uint8_t pal6[768];
static uint8_t dark[256];
static int have_dark;
static Quant q;
static char outdir[512];
static int sprite_panel;

static const char *outpath(const char *name);

/* The videos (video.h): all of video_names, or just one (only != NULL). */
static const char *anim_dir;
static VideoOpts vopts = { 320, 240, 0 };

static int convert_videos(const char *game, const char *only)
{
    const char *dirs[2];
    char vdir[600];
    int n = 0, i, rc = 0, done = 0;
    unsigned long total = 0, b;
    dirs[n++] = game;
    if (anim_dir)
        dirs[n++] = anim_dir;
    snprintf(vdir, sizeof vdir, "%s", outpath("video"));
    mkdir(vdir, 0755); /* there already: fine */
    for (i = 0; only ? i == 0 : video_names[i] != NULL; i++) {
        int r = video_convert(only ? only : video_names[i], dirs, n, vdir, &vopts, &b);
        if (r < 0)
            rc = r;
        else if (r == 0)
            done++, total += b;
    }
    printf("videos: %d converted, %lu KB\n", done, total / 1024);
    return rc < 0 ? 10 : 0;
}

static const char *outpath(const char *name)
{
    static char buf[1024];
    size_t n = strlen(outdir);
    snprintf(buf, sizeof buf, "%s%s%s", outdir, (n && outdir[n - 1] != '/' && outdir[n - 1] != ':') ? "/" : "", name);
    return buf;
}

#ifdef __amigaos__
/* libnix swaps to a stack this big at startup: the shell or Installer gives ~4 KB. */
unsigned long __stack = 262144;
#endif

/* dir + name, with a separator only where AmigaDOS and Unix need one ("CD0:" + "DATA"). */
static void join(char *buf, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(buf, size, "%s%s%s", dir, (n && dir[n - 1] != '/' && dir[n - 1] != ':') ? "/" : "", name);
}

static double luma6(int i)
{
    return pal6[i * 3] * 0.30 + pal6[i * 3 + 1] * 0.59 + pal6[i * 3 + 2] * 0.11;
}

/* The original keeps 14 palette transform tables (256 bytes each) back to back; table 2
 * is the strong darkening used for shadows. Find it by its shape rather than by offset,
 * so any build of HEROES2.EXE works: table k+1 must be darker than k, and all darker
 * than the identity, across the art's colour range 10..245. */
static int find_dark_table(const uint8_t *exe, size_t len)
{
    size_t off;
    int i, k;
    for (off = 0; off + 256 * 4 <= len; off++) {
        const uint8_t *t = exe + off;
        int ok = 1, changed = 0, odd = 0;
        for (i = 10; i < 246 && ok; i++) {
            double l0 = luma6(i), l[4];
            for (k = 0; k < 4; k++) {
                if (t[k * 256 + i] < 10 || t[k * 256 + i] > 245) {
                    ok = 0;
                    break;
                }
                l[k] = luma6(t[k * 256 + i]);
            }
            if (!ok)
                break;
            /* table 2 (strong) <= 3 <= 4 <= 5 (light) <= identity; the colour-cycling
             * entries do not follow this, so allow a handful of exceptions */
            if (l[0] > l[1] + 0.5 || l[1] > l[2] + 0.5 || l[2] > l[3] + 0.5 || l[3] > l0 + 0.5)
                if (++odd > 8)
                    ok = 0;
            if (t[i] != i)
                changed++;
        }
        if (ok && changed > 200) {
            memcpy(dark, t, 256);
            return (int)off;
        }
    }
    return -1;
}

static void histogram(uint32_t hist[256])
{
    int a;
    unsigned e;
    memset(hist, 0, 256 * sizeof(uint32_t));
    for (a = 0; a < naggs; a++)
        for (e = 0; e < aggs[a]->count; e++) {
            const AggEntry *ent = &aggs[a]->ent[e];
            size_t nl = strlen(ent->name);
            uint8_t *d;
            if (nl < 4)
                continue;
            if (!strcmp(ent->name + nl - 4, ".ICN")) {
                int n, i;
                size_t k;
                d = agg_load(aggs[a], ent);
                n = icn_count(d, ent->size);
                for (i = 0; i < n; i++) {
                    Sprite s;
                    if (icn_decode(d, ent->size, i, &s) == 0 && !(s.flags & 0x20))
                        for (k = 0; k < (size_t)s.w * s.h; k++)
                            if (s.kind[k] == PX_OPAQUE)
                                hist[s.pix[k]]++;
                    sprite_free(&s);
                }
                free(d);
            } else if (!strcmp(ent->name + nl - 4, ".TIL")) {
                size_t k;
                d = agg_load(aggs[a], ent);
                for (k = 6; k < ent->size; k++)
                    hist[d[k]]++;
                free(d);
            }
        }
}

/* ---- sprite cache shared by the bank writer and the reference renderer ---- */

typedef struct {
    uint8_t icn_type, index;
    int16_t ox, oy;
    uint16_t w, h;
    uint8_t *pix, *kind; /* pix already remapped to the new palette */
    uint8_t *opix;       /* original indices, for the reference render */
} BankSprite;

static BankSprite *bank;
static int nbank, capbank;
static int bank_lookup[64][256]; /* icn_type, index -> bank id + 1 */
static uint8_t *icn_data[64];
static size_t icn_len[64];

static int bank_get(unsigned icn_type, unsigned index)
{
    BankSprite *b;
    Sprite s;
    size_t k;
    if (bank_lookup[icn_type][index])
        return bank_lookup[icn_type][index] - 1;
    if (!icn_data[icn_type]) {
        char name[32];
        const char *base = mp2_icn_name(icn_type);
        if (!base)
            return -1;
        snprintf(name, sizeof name, "%s.ICN", base);
        icn_data[icn_type] = agg_load_any(aggs, naggs, name, &icn_len[icn_type]);
        if (!icn_data[icn_type]) {
            fprintf(stderr, "h2conv: warning: %s missing\n", name);
            return -1;
        }
    }
    if (icn_decode(icn_data[icn_type], icn_len[icn_type], (int)index, &s) != 0)
        return -1;
    if (nbank == capbank) {
        capbank = capbank ? capbank * 2 : 512;
        bank = realloc(bank, (size_t)capbank * sizeof(BankSprite));
        if (!bank)
            die("out of memory");
    }
    b = &bank[nbank];
    b->icn_type = (uint8_t)icn_type;
    b->index = (uint8_t)index;
    b->ox = s.ox;
    b->oy = s.oy;
    b->w = s.w;
    b->h = s.h;
    b->kind = s.kind;
    b->opix = s.pix;
    b->pix = xmalloc((size_t)s.w * s.h);
    for (k = 0; k < (size_t)s.w * s.h; k++)
        b->pix[k] = q.map[s.pix[k]];
    bank_lookup[icn_type][index] = ++nbank;
    return nbank - 1;
}

/* ---- reference renderer ---- */

static void blit_ref(uint8_t *fb, uint8_t *sh, int fw, int fh, const BankSprite *b, int x0, int y0, int orig)
{
    int x, y;
    for (y = 0; y < b->h; y++) {
        int dy = y0 + b->oy + y;
        if (dy < 0 || dy >= fh)
            continue;
        for (x = 0; x < b->w; x++) {
            int dx = x0 + b->ox + x;
            uint8_t k = b->kind[y * b->w + x];
            if (dx < 0 || dx >= fw)
                continue;
            if (k == PX_OPAQUE) {
                fb[dy * fw + dx] = orig ? b->opix[y * b->w + x] : b->pix[y * b->w + x];
                sh[dy * fw + dx] = 0;
            } else if (k == PX_SHADOW) {
                sh[dy * fw + dx] = 1;
            }
        }
    }
}

static void write_ppm(const char *path, const uint8_t *fb, const uint8_t *sh, int w, int h, int orig)
{
    FILE *f = fopen(path, "wb");
    int i;
    if (!f)
        die("cannot create %s", path);
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (i = 0; i < w * h; i++) {
        uint8_t rgb[3];
        int c = fb[i], s;
        if (orig) {
            if (sh[i])
                c = have_dark ? dark[c] : c;
            for (s = 0; s < 3; s++)
                rgb[s] = (uint8_t)(pal6[c * 3 + s] * 255 / 63);
            if (sh[i] && !have_dark)
                for (s = 0; s < 3; s++)
                    rgb[s] /= 2;
        } else {
            if (sh[i])
                c |= Q_BASE;
            memcpy(rgb, q.rgb[c], 3);
        }
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* ---- animation ---- */

typedef struct {
    int base, n, first; /* bank ids; frames are anim_ids[first .. first + n) */
} Anim;

static Anim *anims;
static int nanims;
static int *anim_ids, nanim_ids;
static int anim_of[8192]; /* bank id -> anim index + 1 */

/* Frame count of an animated part: the low bits of its ICN header flags byte. */
static int anim_frames(unsigned icn_type, unsigned index)
{
    const uint8_t *d = icn_data[icn_type];
    if (!d || (int)index >= icn_count(d, icn_len[icn_type]))
        return 0;
    return d[6 + index * 13 + 8] & 0x1F;
}

static void collect_anims(const Map *m)
{
    int i, k;
    anims = xcalloc((size_t)m->num_parts, sizeof(Anim));
    anim_ids = xcalloc((size_t)m->num_parts * 32, sizeof(int));
    for (i = 0; i < m->num_parts; i++) {
        const MapPart *p = &m->parts[i];
        int base = bank_get(p->icn_type, p->index), n;
        if (!p->animated || base < 0 || anim_of[base])
            continue;
        n = anim_frames(p->icn_type, p->index);
        if (n <= 0 || p->index + n >= 256)
            continue;
        anims[nanims].base = base;
        anims[nanims].first = nanim_ids;
        for (k = 1; k <= n; k++) {
            int id = bank_get(p->icn_type, p->index + k);
            if (id >= 0)
                anim_ids[nanim_ids + anims[nanims].n++] = id;
        }
        if (!anims[nanims].n)
            continue;
        nanim_ids += anims[nanims].n;
        anim_of[base] = ++nanims;
    }
}

/* ---- scene ---- */

typedef struct {
    int til, flags;
} TileVariant;

static void convert_map(const char *mappath, const uint8_t *til, size_t tillen)
{
    size_t len;
    uint8_t *data = load_file(mappath, &len);
    Map m;
    unsigned ntil = rd_le16(til);
    int *variant_of; /* (til*4 + flags) -> variant id + 1 */
    TileVariant *vars;
    int nvars = 0, i, j, pass;
    OutBuf o;
    uint8_t *fb, *sh, *ofb, *osh;
    int fw, fh;
    uint32_t chip_sprites, *imgoff, *maskoff, *shoff;

    if (mp2_load(data, len, &m) != 0)
        die("%s is not a valid MP2 map", mappath);
    printf("map %s: %dx%d, %d object parts\n", mappath, m.w, m.h, m.num_parts);

    if (rd_le16(til + 2) != TILE || rd_le16(til + 4) != TILE || tillen < 6 + (size_t)ntil * TILE * TILE)
        die("GROUND32.TIL has an unexpected layout");

    /* Terrain variants actually used. */
    variant_of = xcalloc(ntil * 4u, sizeof(int));
    vars = xcalloc((size_t)m.w * m.h, sizeof(TileVariant));
    for (i = 0; i < m.w * m.h; i++) {
        MapTile *t = &m.tiles[i];
        int key = (t->terrain % ntil) * 4 + t->terrain_flags;
        if (!variant_of[key]) {
            vars[nvars].til = t->terrain % ntil;
            vars[nvars].flags = t->terrain_flags;
            variant_of[key] = ++nvars;
        }
    }

    ob_init(&o);
    ob_bytes(&o, "H2TL", 4);
    ob_be16(&o, (unsigned)nvars);
    ob_be16(&o, TILE);
    for (i = 0; i < nvars; i++) {
        uint8_t px[TILE * TILE];
        const uint8_t *src = til + 6 + (size_t)vars[i].til * TILE * TILE;
        int x, y;
        for (y = 0; y < TILE; y++)
            for (x = 0; x < TILE; x++) {
                int sx = (vars[i].flags & 2) ? TILE - 1 - x : x;
                int sy = (vars[i].flags & 1) ? TILE - 1 - y : y;
                px[y * TILE + x] = q.map[src[sy * TILE + sx]];
            }
        planar_put_image(&o, px, NULL, TILE, TILE);
    }
    ob_save(&o, outpath("tiles.bin"));
    printf("  tiles.bin: %d terrain variants, %lu bytes\n", nvars, (unsigned long)o.len);
    ob_free(&o);

    /* Sprite bank: every part the map references, and the frames of animated ones. */
    for (i = 0; i < m.num_parts; i++)
        bank_get(m.parts[i].icn_type, m.parts[i].index);
    collect_anims(&m);

    imgoff = xcalloc((size_t)nbank + 1, sizeof(uint32_t));
    maskoff = xcalloc((size_t)nbank + 1, sizeof(uint32_t));
    shoff = xcalloc((size_t)nbank + 1, sizeof(uint32_t));
    {
        OutBuf blob;
        ob_init(&blob);
        for (i = 0; i < nbank; i++) {
            BankSprite *b = &bank[i];
            size_t k, n = (size_t)b->w * b->h;
            int opaque = 0, shadow = 0;
            for (k = 0; k < n; k++) {
                opaque += b->kind[k] == PX_OPAQUE;
                shadow += b->kind[k] == PX_SHADOW;
            }
            imgoff[i] = maskoff[i] = shoff[i] = 0xFFFFFFFFu;
            if (opaque) {
                uint8_t *keep = xmalloc(n);
                for (k = 0; k < n; k++)
                    keep[k] = b->kind[k] == PX_OPAQUE;
                imgoff[i] = planar_put_image(&blob, b->pix, keep, b->w, b->h);
                maskoff[i] = planar_put_mask(&blob, b->kind, PX_OPAQUE, b->w, b->h, 1);
                free(keep);
            }
            if (shadow)
                shoff[i] = planar_put_mask(&blob, b->kind, PX_SHADOW, b->w, b->h, 0);
        }
        /* The blitter reads one word past a sprite's last row when it shifts. */
        ob_be32(&blob, 0);
        chip_sprites = (uint32_t)blob.len;

        ob_init(&o);
        ob_bytes(&o, "H2SP", 4);
        ob_be16(&o, (unsigned)nbank);
        ob_be16(&o, 0);
        for (i = 0; i < nbank; i++) {
            ob_be16(&o, (unsigned)(uint16_t)bank[i].ox);
            ob_be16(&o, (unsigned)(uint16_t)bank[i].oy);
            ob_be16(&o, bank[i].w);
            ob_be16(&o, bank[i].h);
            ob_be32(&o, imgoff[i]);
            ob_be32(&o, maskoff[i]);
            ob_be32(&o, shoff[i]);
        }
        ob_be32(&o, (uint32_t)blob.len);
        ob_bytes(&o, blob.buf, blob.len);
        ob_save(&o, outpath("sprites.bin"));
        printf("  sprites.bin: %d sprites, %lu bytes of chip data\n", nbank, (unsigned long)chip_sprites);
        ob_free(&o);
        ob_free(&blob);
    }

    /* Scene: per tile the terrain variant and the draw list. */
    ob_init(&o);
    ob_bytes(&o, "H2SC", 4);
    ob_be16(&o, (unsigned)m.w);
    ob_be16(&o, (unsigned)m.h);
    {
        uint32_t nparts = 0;
        for (i = 0; i < m.w * m.h; i++) {
            MapTile *t = &m.tiles[i];
            int key = (t->terrain % ntil) * 4 + t->terrain_flags, cnt = 0;
            for (j = 0; j < t->num_parts; j++)
                cnt += bank_lookup[m.parts[t->first_part + j].icn_type][m.parts[t->first_part + j].index] != 0;
            ob_be16(&o, (unsigned)(variant_of[key] - 1));
            ob_be16(&o, (unsigned)cnt);
            ob_be32(&o, nparts);
            nparts += (uint32_t)cnt;
        }
        ob_be32(&o, nparts);
        for (i = 0; i < m.w * m.h; i++) {
            MapTile *t = &m.tiles[i];
            for (j = 0; j < t->num_parts; j++) {
                MapPart *p = &m.parts[t->first_part + j];
                int id = bank_lookup[p->icn_type][p->index];
                if (id)
                    ob_be16(&o, (unsigned)((p->layer << 13) | (id - 1)));
            }
        }
    }
    ob_save(&o, outpath("scene.bin"));
    printf("  scene.bin: %lu bytes\n", (unsigned long)o.len);
    ob_free(&o);

    ob_init(&o);
    ob_bytes(&o, "H2AN", 4);
    ob_be16(&o, (unsigned)nanims);
    for (i = 0; i < nanims; i++) {
        ob_be16(&o, (unsigned)anims[i].base);
        ob_be16(&o, (unsigned)anims[i].n);
        for (j = 0; j < anims[i].n; j++)
            ob_be16(&o, (unsigned)anim_ids[anims[i].first + j]);
    }
    ob_save(&o, outpath("anims.bin"));
    printf("  anims.bin: %d animated sprites, %d frames\n", nanims, nanim_ids);
    ob_free(&o);

    /* Reference renders, in the game's layer order. */
    fw = m.w * TILE;
    fh = m.h * TILE;
    fb = xcalloc((size_t)fw * fh, 1);
    sh = xcalloc((size_t)fw * fh, 1);
    ofb = xcalloc((size_t)fw * fh, 1);
    osh = xcalloc((size_t)fw * fh, 1);
    for (i = 0; i < m.w * m.h; i++) {
        const uint8_t *src = til + 6 + (size_t)(m.tiles[i].terrain % ntil) * TILE * TILE;
        int x, y, fl = m.tiles[i].terrain_flags, tx = (i % m.w) * TILE, ty = (i / m.w) * TILE;
        for (y = 0; y < TILE; y++)
            for (x = 0; x < TILE; x++) {
                int sx = (fl & 2) ? TILE - 1 - x : x, sy = (fl & 1) ? TILE - 1 - y : y;
                uint8_t c = src[sy * TILE + sx];
                ofb[(ty + y) * fw + tx + x] = c;
                fb[(ty + y) * fw + tx + x] = q.map[c];
            }
    }
    for (pass = 0; pass < 4; pass++)
        for (i = 0; i < m.w * m.h; i++) {
            MapTile *t = &m.tiles[i];
            int tx = (i % m.w) * TILE, ty = (i / m.w) * TILE;
            for (j = 0; j < t->num_parts; j++) {
                MapPart *p = &m.parts[t->first_part + j];
                int id = bank_lookup[p->icn_type][p->index], hit;
                switch (pass) {
                case 0: hit = p->layer == L_TERRAIN || p->layer == L_BACKGROUND; break;
                case 1: hit = p->layer == L_SHADOW; break;
                case 2: hit = p->layer == L_OBJECT; break;
                default: hit = p->layer == L_TOP; break;
                }
                if (hit && id) {
                    blit_ref(fb, sh, fw, fh, &bank[id - 1], tx, ty, 0);
                    blit_ref(ofb, osh, fw, fh, &bank[id - 1], tx, ty, 1);
                    if (anim_of[id - 1]) { /* animation frame 0 on top, as the engine shows tick 0 */
                        const Anim *a = &anims[anim_of[id - 1] - 1];
                        blit_ref(fb, sh, fw, fh, &bank[anim_ids[a->first]], tx, ty, 0);
                        blit_ref(ofb, osh, fw, fh, &bank[anim_ids[a->first]], tx, ty, 1);
                    }
                }
            }
        }
    write_ppm(outpath("ref-orig.ppm"), ofb, osh, fw, fh, 1);
    write_ppm(outpath("ref-quant.ppm"), fb, sh, fw, fh, 0);
    ui_build(aggs, naggs, &q, fb, sh, fw, fh, sprite_panel, outpath);
    free(fb);
    free(sh);
    free(ofb);
    free(osh);
    free(imgoff);
    free(maskoff);
    free(shoff);
    free(variant_of);
    free(vars);
    free(anims);
    free(anim_ids);
    mp2_free(&m);
    free(data);
}

int main(int argc, char **argv)
{
    char path[1024];
    uint32_t hist[256];
    uint8_t *pal, *til, *exe;
    size_t len, tillen;
    OutBuf o;
    int i, off;

    const char *step = "all";
    unsigned part = 0, parts = 1;

    /* -t aga | rtg: the display target (io.h conv_rtg; docs/rtg.md) */
    if (argc > 2 && !strcmp(argv[1], "-t")) {
        if (!strcmp(argv[2], "rtg"))
            conv_rtg = 1;
        else if (strcmp(argv[2], "aga"))
            die("unknown target %s (aga, rtg)", argv[2]);
        argc -= 2;
        argv += 2;
    }
    if (argc > 1 && !strcmp(argv[1], "-s")) {
        sprite_panel = 1;
        argc--;
        argv++;
    }
    /* the videos' options: -anim <drawer>, -vfps N */
    while (argc > 2 && (!strcmp(argv[1], "-anim") || !strcmp(argv[1], "-vfps"))) {
        if (!strcmp(argv[1], "-anim"))
            anim_dir = argv[2];
        else
            vopts.max_fps = atoi(argv[2]);
        argc -= 2;
        argv += 2;
    }
    /* -step NAME: one step of the conversion, for the installer's progress bar. "palette"
     * first (it writes pal.bin and remap.bin, which the other steps read back), then
     * "ground", "objects K/N" for K = 1..N, "fog", "battle", "town", "menu", "hero", "adventure", "ui". */
    if (argc > 2 && !strcmp(argv[1], "-step")) {
        step = argv[2];
        if (!strncmp(step, "objects", 7) && sscanf(step + 7, "%u/%u", &part, &parts) == 2 && part >= 1 && part <= parts)
            part--;
        else
            part = 0, parts = 1;
        argc -= 2;
        argv += 2;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: h2conv [-t aga|rtg] [-s] [-anim drawer] [-vfps n] [-step palette|ground|objectsK/N|fog|battle|town|menu|hero|adventure|ui|video[:NAME]] <game dir> <out dir> [map file]\n");
        return 10;
    }
    snprintf(outdir, sizeof outdir, "%s", argv[2]);
    menu_set_game_dir(argv[1]); /* the menu step's X_IVY palette */
    if (!strncmp(step, "video", 5)) /* the videos need neither the archives nor the palette */
        return convert_videos(argv[1], step[5] == ':' ? step + 6 : NULL);

    join(path, sizeof path, argv[1], "DATA/HEROES2X.AGG");
    if (agg_open(&agg_x, path) == 0)
        aggs[naggs++] = &agg_x;
    join(path, sizeof path, argv[1], "DATA/HEROES2.AGG");
    if (agg_open(&agg_main, path) != 0)
        die("cannot open %s", path);
    aggs[naggs++] = &agg_main;
    printf("archives: HEROES2.AGG (%u entries)%s\n", agg_main.count, naggs > 1 ? " + HEROES2X.AGG" : "");

    pal = agg_load_any(aggs, naggs, "KB.PAL", &len);
    if (!pal || len != 768)
        die("KB.PAL missing or malformed");
    memcpy(pal6, pal, 768);
    free(pal);

    if (strcmp(step, "all") && strcmp(step, "palette")) {
        /* A later step: the palette the first step made. */
        uint8_t *rgb, *map;
        size_t n1, n2;
        rgb = load_file(outpath("pal.bin"), &n1);
        map = load_file(outpath("remap.bin"), &n2);
        if (n1 != 768 || n2 != 256)
            die("run the palette step first");
        memcpy(q.rgb, rgb, 768);
        memcpy(q.map, map, 256);
        free(rgb);
        free(map);
        til = agg_load_any(aggs, naggs, "GROUND32.TIL", &tillen);
        if (!strcmp(step, "ground") && til)
            banks_write_ground(til, tillen, &q, sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS, outpath);
        else if (!strncmp(step, "objects", 7))
            banks_write_objects_part(aggs, naggs, &q, outpath, part, parts);
        else if (!strcmp(step, "fog"))
            banks_write_fog(aggs, naggs, &q, outpath);
        else if (!strcmp(step, "battle"))
            battle_write(aggs, naggs, &q, outpath);
        else if (!strcmp(step, "town"))
            town_write(aggs, naggs, &q, outpath);
        else if (!strcmp(step, "menu"))
            menu_write(aggs, naggs, &q, outpath);
        else if (!strcmp(step, "hero"))
            hero_write(aggs, naggs, &q, outpath);
        else if (!strcmp(step, "adventure"))
            adventure_write(aggs, naggs, pal6, &q, outpath);
        else if (!strcmp(step, "ui"))
            ui_build(aggs, naggs, &q, NULL, NULL, 0, 0, sprite_panel, outpath);
        else
            die("unknown step %s", step);
        free(til);
        agg_close(&agg_main);
        agg_close(&agg_x);
        return 0;
    }

    if (conv_rtg) { /* the original palette as it is: nothing to search or reduce */
        quant_identity(pal6, &q);
        printf("palette: the original 256 colours (RTG)\n");
    } else {
        join(path, sizeof path, argv[1], "HEROES2.EXE");
        {
            FILE *f = fopen(path, "rb");
            if (f) {
                fclose(f);
                exe = load_file(path, &len);
                off = find_dark_table(exe, len);
                have_dark = off >= 0;
                if (have_dark)
                    printf("shadow table: found in HEROES2.EXE at 0x%x\n", off);
                else
                    printf("shadow table: not found in HEROES2.EXE, approximating\n");
                free(exe);
            } else {
                printf("shadow table: no HEROES2.EXE, approximating\n");
            }
        }

        histogram(hist);
        quant_build(pal6, hist, have_dark ? dark : NULL, sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS, &q);
        printf("palette: 236 -> %d colours (+%d shadow), mean error %.2f, worst %.1f (of 255)\n",
               Q_BASE - (sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS), Q_BASE - (sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS), q.mean_err,
               q.max_err);
    }

    ob_init(&o);
    for (i = 0; i < 256; i++)
        ob_bytes(&o, q.rgb[i], 3);
    ob_save(&o, outpath("pal.bin"));
    ob_free(&o);
    ob_init(&o);
    ob_bytes(&o, q.map, 256);
    ob_save(&o, outpath("remap.bin"));
    ob_free(&o);
    if (!strcmp(step, "palette")) {
        agg_close(&agg_main);
        agg_close(&agg_x);
        return 0;
    }

    til = agg_load_any(aggs, naggs, "GROUND32.TIL", &tillen);
    if (!til)
        die("GROUND32.TIL missing");
    banks_write_ground(til, tillen, &q, sprite_panel ? UI_SPRITE_COLOURS : UI_RESERVED_COLOURS, outpath);
    banks_write_objects(aggs, naggs, &q, outpath);
    banks_write_fog(aggs, naggs, &q, outpath);
    battle_write(aggs, naggs, &q, outpath);
    town_write(aggs, naggs, &q, outpath);
    menu_write(aggs, naggs, &q, outpath);
    hero_write(aggs, naggs, &q, outpath);
    adventure_write(aggs, naggs, pal6, &q, outpath);
    if (argc > 3)
        convert_map(argv[3], til, tillen);
    else
        ui_build(aggs, naggs, &q, NULL, NULL, 0, 0, sprite_panel, outpath);
    free(til);
    if (argc <= 3 && !sprite_panel && !conv_rtg && convert_videos(argv[1], NULL)) /* -s: the sprite panel variant only; RTG: later */
        return 10;

    for (i = 0; i < 64; i++)
        free(icn_data[i]);
    agg_close(&agg_main);
    agg_close(&agg_x);
    return 0;
}
