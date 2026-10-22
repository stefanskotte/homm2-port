/* Smacker video decoder (see smk.h). */
#include "smk.h"

#include <stdlib.h>
#include <string.h>

#define SMK_BRANCH 0x80000000u
#define SMK_CACHE 0x40000000u
#define SMK_MASK 0x3FFFFFFFu

enum { T_MMAP, T_MCLR, T_FULL, T_TYPE };

/* ---------------------------------------------------------------- the bit stream (LSB first) */

typedef struct {
    const uint8_t *p, *end;
    uint32_t acc;  /* bits not consumed yet, the next one in bit 0 */
    int n;         /* how many */
    int overrun;   /* read past the end (zeros were returned) */
} Bits;

static void bits_init(Bits *b, const uint8_t *p, uint32_t len)
{
    b->p = p;
    b->end = p + len;
    b->acc = 0;
    b->n = 0;
    b->overrun = 0;
}

static inline void bits_fill(Bits *b)
{
    while (b->n <= 24) {
        uint32_t v = 0;
        if (b->p < b->end)
            v = *b->p++;
        else
            b->overrun = 1;
        b->acc |= v << b->n;
        b->n += 8;
    }
}

static inline int bit1(Bits *b)
{
    int v;
    if (b->n == 0)
        bits_fill(b);
    v = (int)(b->acc & 1);
    b->acc >>= 1;
    b->n--;
    return v;
}

static inline int bits8(Bits *b)
{
    int v;
    if (b->n < 8)
        bits_fill(b);
    v = (int)(b->acc & 0xFF);
    b->acc >>= 8;
    b->n -= 8;
    return v;
}

/* ---------------------------------------------------------------- Huffman trees */

/* The 8-bit trees: nodes as in the 16-bit ones (array, left child next, right child stored). */
typedef struct {
    uint16_t node[512];
    int size;
} Tree8;

static int tree8_rec(Tree8 *t, Bits *b, int depth)
{
    if (t->size >= 511 || depth > 256)
        return -1;
    if (bit1(b)) {
        int at = t->size++;
        if (tree8_rec(t, b, depth + 1))
            return -1;
        t->node[at] = (uint16_t)(0x8000 | t->size);
        return tree8_rec(t, b, depth + 1);
    }
    t->node[t->size++] = (uint16_t)bits8(b);
    return 0;
}

/* A leading 1 bit: a tree follows (0: none, every value 0); a trailing 0 bit. */
static int tree8_build(Tree8 *t, Bits *b)
{
    t->size = 0;
    if (bit1(b)) {
        if (tree8_rec(t, b, 0))
            return -1;
    } else
        t->node[0] = 0, t->size = 1;
    return bit1(b) ? -1 : 0;
}

static inline int tree8_get(const Tree8 *t, Bits *b)
{
    int i = 0;
    while (t->node[i] & 0x8000)
        i = bit1(b) ? (t->node[i] & 0x7FFF) : i + 1;
    return t->node[i];
}

static int tree16_rec(SmkTree16 *t, Bits *b, const Tree8 *lo, const Tree8 *hi, const uint16_t esc[3], int depth)
{
    if (t->size >= t->cap || depth > 1024)
        return -1;
    if (bit1(b)) {
        uint32_t at = t->size++;
        if (tree16_rec(t, b, lo, hi, esc, depth + 1))
            return -1;
        t->tree[at] = SMK_BRANCH | t->size;
        return tree16_rec(t, b, lo, hi, esc, depth + 1);
    } else {
        uint32_t v = (uint32_t)tree8_get(lo, b);
        v |= (uint32_t)tree8_get(hi, b) << 8;
        /* the three escape values stand for the recently used values */
        if (v == esc[0])
            v = SMK_CACHE | 0;
        else if (v == esc[1])
            v = SMK_CACHE | 1;
        else if (v == esc[2])
            v = SMK_CACHE | 2;
        t->tree[t->size++] = v;
    }
    return 0;
}

static int tree16_build(SmkTree16 *t, Bits *b, uint32_t alloc)
{
    Tree8 lo, hi;
    uint16_t esc[3];
    int i;
    free(t->tree);
    t->tree = NULL;
    t->size = 0;
    memset(t->cache, 0, sizeof t->cache);
    if (!bit1(b)) { /* no tree: every value 0 */
        t->cap = 1;
        if (!(t->tree = malloc(sizeof(uint32_t))))
            return -1;
        t->tree[0] = 0;
        t->size = 1;
        return 0;
    }
    if (tree8_build(&lo, b) || tree8_build(&hi, b))
        return -1;
    for (i = 0; i < 3; i++) {
        esc[i] = (uint16_t)bits8(b);
        esc[i] |= (uint16_t)(bits8(b) << 8);
    }
    if (alloc < 12)
        return -1;
    t->cap = (alloc - 12) / 4;
    if (t->cap < 1)
        t->cap = 1;
    if (!(t->tree = malloc(t->cap * sizeof(uint32_t))))
        return -1;
    if (tree16_rec(t, b, &lo, &hi, esc, 0))
        return -1;
    return bit1(b) ? -1 : 0;
}

static inline uint32_t tree16_get(SmkTree16 *t, Bits *b)
{
    uint32_t i = 0, v;
    while (t->tree[i] & SMK_BRANCH)
        i = bit1(b) ? (t->tree[i] & SMK_MASK) : i + 1;
    v = t->tree[i];
    if (v & SMK_CACHE)
        v = t->cache[v & 3];
    if (t->cache[0] != v) {
        t->cache[2] = t->cache[1];
        t->cache[1] = t->cache[0];
        t->cache[0] = (uint16_t)v;
    }
    return v;
}

/* ---------------------------------------------------------------- the file */

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

void smk_close(Smk *s)
{
    int i;
    if (s->f)
        fclose(s->f);
    for (i = 0; i < 4; i++)
        free(s->tree[i].tree);
    for (i = 0; i < SMK_TRACKS; i++)
        free(s->audio[i]);
    free(s->chunk_size);
    free(s->chunk_off);
    free(s->frame_type);
    free(s->chunk);
    free(s->pix);
    memset(s, 0, sizeof *s);
}

int smk_open(Smk *s, const char *path)
{
    uint8_t h[104], *trees = NULL;
    uint32_t n, i, tree_len, tree_alloc[4], off;
    int32_t rate;
    Bits b;
    memset(s, 0, sizeof *s);
    if (!(s->f = fopen(path, "rb")))
        return -1;
    if (fread(h, 1, sizeof h, s->f) != sizeof h || memcmp(h, "SMK", 3) || (h[3] != '2' && h[3] != '4'))
        goto bad;
    s->version = (char)h[3];
    s->w = le32(h + 4);
    s->h = le32(h + 8);
    s->frames = le32(h + 12);
    rate = (int32_t)le32(h + 16);
    s->us_per_frame = rate > 0 ? (uint32_t)rate * 1000 : rate < 0 ? (uint32_t)(-rate) * 10 : 100000;
    s->flags = le32(h + 20);
    if (!s->w || !s->h || s->w > 4096 || s->h > 4096 || !s->frames || s->frames > 100000)
        goto bad;
    tree_len = le32(h + 52);
    for (i = 0; i < 4; i++)
        tree_alloc[i] = le32(h + 56 + 4 * i);
    for (i = 0; i < SMK_TRACKS; i++) {
        uint32_t r = le32(h + 72 + 4 * i);
        if (!(r & 0x40000000))
            continue;
        s->track_rate[i] = r & 0xFFFFFF;
        s->track_bits[i] = (r & 0x20000000) ? 16 : 8;
        s->track_channels[i] = (r & 0x10000000) ? 2 : 1;
        s->track_packed[i] = (r & 0x0C000000) ? 2 : (r & 0x80000000) ? 1 : 0; /* 2: Bink audio, not supported */
    }
    n = s->frames + (s->flags & 1);
    s->chunk_size = calloc(n, sizeof(uint32_t));
    s->chunk_off = calloc(n, sizeof(uint32_t));
    s->frame_type = calloc(n, 1);
    if (!s->chunk_size || !s->chunk_off || !s->frame_type)
        goto bad;
    for (i = 0; i < n; i++) {
        uint8_t v[4];
        if (fread(v, 1, 4, s->f) != 4)
            goto bad;
        s->chunk_size[i] = le32(v) & ~3u; /* bit 0: a key frame */
    }
    if (fread(s->frame_type, 1, n, s->f) != n)
        goto bad;
    if (!(trees = malloc(tree_len + 8)) || fread(trees, 1, tree_len, s->f) != tree_len)
        goto bad;
    bits_init(&b, trees, tree_len);
    for (i = 0; i < 4; i++)
        if (tree16_build(&s->tree[i], &b, tree_alloc[i]))
            goto bad;
    free(trees);
    trees = NULL;
    off = (uint32_t)ftell(s->f);
    for (i = 0; i < n; i++) {
        s->chunk_off[i] = off;
        off += s->chunk_size[i];
    }
    if (!(s->pix = calloc(s->w, s->h)))
        goto bad;
    return 0;
bad:
    free(trees);
    smk_close(s);
    return -2;
}

int smk_rewind(Smk *s)
{
    s->cur = 0;
    memset(s->pix, 0, (size_t)s->w * s->h);
    memset(s->pal, 0, sizeof s->pal);
    return 0;
}

/* ---------------------------------------------------------------- one frame */

static void decode_palette(Smk *s, const uint8_t *p, uint32_t len)
{
    uint8_t old[768];
    int i = 0;
    const uint8_t *end = p + len;
    memcpy(old, s->pal, sizeof old);
    while (i < 256 && p < end) {
        uint8_t c = *p++;
        if (c & 0x80) { /* keep the next c + 1 entries */
            i += (c & 0x7F) + 1;
        } else if (c & 0x40) { /* c + 1 entries of the old palette from entry src */
            int k, n = (c & 0x3F) + 1, src;
            if (p >= end)
                break;
            src = *p++;
            for (k = 0; k < n && i < 256 && src + k < 256; k++, i++)
                memcpy(s->pal + i * 3, old + (src + k) * 3, 3);
        } else { /* an entry, 6 bits per component */
            int k;
            if (end - p < 2)
                break;
            for (k = 0; k < 3; k++) {
                uint8_t v = (uint8_t)((k == 0 ? c : *p++) & 0x3F);
                s->pal[i * 3 + k] = (uint8_t)((v << 2) | (v >> 4));
            }
            i++;
        }
    }
}

static int put_audio(Smk *s, int t, uint32_t need)
{
    if (s->audio_cap[t] < need) {
        uint8_t *n = realloc(s->audio[t], need);
        if (!n)
            return -1;
        s->audio[t] = n;
        s->audio_cap[t] = need;
    }
    return 0;
}

static int decode_audio(Smk *s, int t, const uint8_t *p, uint32_t len)
{
    Tree8 tr[4];
    Bits b;
    uint32_t out, k;
    int ch, bits16, c;
    s->audio_len[t] = 0;
    if (s->track_packed[t] == 0) {
        if (put_audio(s, t, len))
            return -1;
        memcpy(s->audio[t], p, len);
        s->audio_len[t] = len;
        return 0;
    }
    if (s->track_packed[t] != 1 || len < 4)
        return -1;
    out = le32(p);
    if (out > 16u * 1024 * 1024 || put_audio(s, t, out + 4))
        return -1;
    bits_init(&b, p + 4, len - 4);
    if (!bit1(&b))
        return 0; /* no data */
    ch = bit1(&b) ? 2 : 1;
    bits16 = bit1(&b);
    /* the trees: [0] (low byte) and [1] (high byte) of the first channel, [2] [3] the second */
    for (c = 0; c < ch; c++) {
        if (tree8_build(&tr[c * 2], &b))
            return -1;
        if (bits16 && tree8_build(&tr[c * 2 + 1], &b))
            return -1;
    }
    if (bits16) {
        int16_t *o = (int16_t *)s->audio[t];
        int16_t prev[2];
        uint32_t n = out / 2;
        /* the first sample of each channel, high byte first; the second channel's first */
        for (c = ch - 1; c >= 0; c--) {
            int hi = bits8(&b), lo = bits8(&b);
            prev[c] = (int16_t)(lo | (hi << 8));
        }
        for (c = 0; c < ch && (uint32_t)c < n; c++)
            o[c] = prev[c];
        for (k = (uint32_t)ch; k < n; k++) {
            c = (int)(k % (uint32_t)ch);
            {
                int lo = tree8_get(&tr[c * 2], &b), hi = tree8_get(&tr[c * 2 + 1], &b);
                prev[c] = (int16_t)(prev[c] + (int16_t)(lo | (hi << 8)));
            }
            o[k] = prev[c];
        }
    } else {
        uint8_t *o = s->audio[t];
        uint8_t prev[2];
        for (c = ch - 1; c >= 0; c--)
            prev[c] = (uint8_t)bits8(&b);
        for (c = 0; c < ch && (uint32_t)c < out; c++)
            o[c] = prev[c];
        for (k = (uint32_t)ch; k < out; k++) {
            c = (int)(k % (uint32_t)ch);
            prev[c] = (uint8_t)(prev[c] + (uint8_t)tree8_get(&tr[c * 2], &b));
            o[k] = prev[c];
        }
    }
    s->audio_len[t] = out;
    return 0;
}

static const uint16_t run_len[64] = {
    1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19,  20,  21,  22,   23,   24,
    25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43,  44,  45,  46,   47,   48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 128, 256, 512, 1024, 2048};

static void decode_video(Smk *s, const uint8_t *p, uint32_t len)
{
    Bits b;
    uint32_t w = s->w, bw = w / 4, blocks = bw * (s->h / 4), blk = 0;
    int i;
    bits_init(&b, p, len);
    for (i = 0; i < 4; i++)
        memset(s->tree[i].cache, 0, sizeof s->tree[i].cache);
    while (blk < blocks) {
        uint32_t v = tree16_get(&s->tree[T_TYPE], &b);
        int type = (int)(v & 3), n = run_len[(v >> 2) & 0x3F];
        uint8_t data = (uint8_t)(v >> 8);
        if (type == 1 && s->version == '4') {
            if (bit1(&b))
                type = 4;
            else if (bit1(&b))
                type = 5;
        }
        while (n-- > 0 && blk < blocks) {
            uint8_t *o = s->pix + (blk / bw) * 4 * w + (blk % bw) * 4;
            int k;
            switch (type) {
            case 0: { /* two colours and a 16-bit mask */
                uint32_t c = tree16_get(&s->tree[T_MCLR], &b), m = tree16_get(&s->tree[T_MMAP], &b);
                uint8_t c1 = (uint8_t)(c >> 8), c0 = (uint8_t)c;
                for (k = 0; k < 4; k++, o += w, m >>= 4) {
                    o[0] = (m & 1) ? c1 : c0;
                    o[1] = (m & 2) ? c1 : c0;
                    o[2] = (m & 4) ? c1 : c0;
                    o[3] = (m & 8) ? c1 : c0;
                }
                break;
            }
            case 1: /* full block: two pixels per value, right half first */
                for (k = 0; k < 4; k++, o += w) {
                    uint32_t a = tree16_get(&s->tree[T_FULL], &b), c = tree16_get(&s->tree[T_FULL], &b);
                    o[3] = (uint8_t)(a >> 8), o[2] = (uint8_t)a;
                    o[1] = (uint8_t)(c >> 8), o[0] = (uint8_t)c;
                }
                break;
            case 2: /* unchanged */
                break;
            case 3: /* one colour */
                for (k = 0; k < 4; k++, o += w)
                    o[0] = o[1] = o[2] = o[3] = data;
                break;
            case 4: /* SMK4 double block: 2x2 pixels per colour */
                for (k = 0; k < 2; k++) {
                    uint32_t a = tree16_get(&s->tree[T_FULL], &b);
                    int r;
                    for (r = 0; r < 2; r++, o += w) {
                        o[0] = o[1] = (uint8_t)a;
                        o[2] = o[3] = (uint8_t)(a >> 8);
                    }
                }
                break;
            case 5: /* SMK4 half block: rows doubled */
                for (k = 0; k < 2; k++) {
                    uint32_t a = tree16_get(&s->tree[T_FULL], &b), c = tree16_get(&s->tree[T_FULL], &b);
                    o[3] = o[w + 3] = (uint8_t)(a >> 8), o[2] = o[w + 2] = (uint8_t)a;
                    o[1] = o[w + 1] = (uint8_t)(c >> 8), o[0] = o[w] = (uint8_t)c;
                    o += 2 * w;
                }
                break;
            }
            blk++;
        }
    }
}

int smk_next(Smk *s)
{
    uint32_t len, sz;
    const uint8_t *p;
    uint8_t type;
    int t;
    if (s->cur >= s->frames)
        return -1;
    len = s->chunk_size[s->cur];
    type = s->frame_type[s->cur];
    if (len + 8 > s->chunk_cap) {
        uint8_t *n = realloc(s->chunk, len + 8);
        if (!n)
            return -1;
        s->chunk = n;
        s->chunk_cap = len + 8;
    }
    if (fseek(s->f, (long)s->chunk_off[s->cur], SEEK_SET) || fread(s->chunk, 1, len, s->f) != len)
        return -1;
    s->cur++;
    p = s->chunk;
    s->pal_changed = 0;
    if (type & 1) { /* the palette: its length / 4 in the first byte */
        if (!len)
            return -1;
        sz = 4u * p[0];
        if (sz == 0 || sz > len)
            return -1;
        decode_palette(s, p + 1, sz - 1);
        s->pal_changed = 1;
        p += sz;
        len -= sz;
    }
    for (t = 0; t < SMK_TRACKS; t++) {
        s->audio_len[t] = 0;
        if (!(type & (2 << t)))
            continue;
        if (len < 4)
            return -1;
        sz = le32(p);
        if (sz < 4 || sz > len)
            return -1;
        if (s->track_rate[t] && decode_audio(s, t, p + 4, sz - 4))
            s->audio_len[t] = 0;
        p += sz;
        len -= sz;
    }
    if (!s->audio_only)
        decode_video(s, p, len);
    return 0;
}
