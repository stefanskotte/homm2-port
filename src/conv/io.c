#include "io.h"

#include <stdarg.h>
#include <string.h>

void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("h2conv: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(20);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        die("out of memory (%lu bytes)", (unsigned long)n);
    return p;
}

void *xcalloc(size_t n, size_t sz)
{
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p)
        die("out of memory (%lu bytes)", (unsigned long)(n * sz));
    return p;
}

void ob_init(OutBuf *o)
{
    o->len = 0;
    o->cap = 65536;
    o->buf = xmalloc(o->cap);
}

void ob_free(OutBuf *o)
{
    free(o->buf);
    o->buf = NULL;
    o->len = o->cap = 0;
}

static void ob_grow(OutBuf *o, size_t extra)
{
    if (o->len + extra <= o->cap)
        return;
    while (o->len + extra > o->cap)
        o->cap *= 2;
    o->buf = realloc(o->buf, o->cap);
    if (!o->buf)
        die("out of memory growing output buffer to %lu bytes", (unsigned long)o->cap);
}

void ob_u8(OutBuf *o, unsigned v)
{
    ob_grow(o, 1);
    o->buf[o->len++] = (uint8_t)v;
}

void ob_be16(OutBuf *o, unsigned v)
{
    ob_grow(o, 2);
    o->buf[o->len++] = (uint8_t)(v >> 8);
    o->buf[o->len++] = (uint8_t)v;
}

void ob_be32(OutBuf *o, uint32_t v)
{
    ob_grow(o, 4);
    o->buf[o->len++] = (uint8_t)(v >> 24);
    o->buf[o->len++] = (uint8_t)(v >> 16);
    o->buf[o->len++] = (uint8_t)(v >> 8);
    o->buf[o->len++] = (uint8_t)v;
}

void ob_bytes(OutBuf *o, const void *p, size_t n)
{
    ob_grow(o, n);
    memcpy(o->buf + o->len, p, n);
    o->len += n;
}

void ob_align(OutBuf *o, size_t a)
{
    while (o->len % a)
        ob_u8(o, 0);
}

void ob_patch_be32(OutBuf *o, size_t at, uint32_t v)
{
    o->buf[at] = (uint8_t)(v >> 24);
    o->buf[at + 1] = (uint8_t)(v >> 16);
    o->buf[at + 2] = (uint8_t)(v >> 8);
    o->buf[at + 3] = (uint8_t)v;
}

void ob_save(const OutBuf *o, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        die("cannot create %s", path);
    if (fwrite(o->buf, 1, o->len, f) != o->len)
        die("write error on %s", path);
    fclose(f);
}

uint8_t *load_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    long n;
    uint8_t *p;
    if (!f)
        die("cannot open %s", path);
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = xmalloc((size_t)n);
    if (fread(p, 1, (size_t)n, f) != (size_t)n)
        die("read error on %s", path);
    fclose(f);
    *len = (size_t)n;
    return p;
}

int conv_rtg;
