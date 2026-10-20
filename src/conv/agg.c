#include "agg.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "io.h"

int agg_open(Agg *a, const char *path)
{
    uint8_t hdr[2], *tab, *names;
    long fsize;
    unsigned i;

    memset(a, 0, sizeof(*a));
    a->f = fopen(path, "rb");
    if (!a->f)
        return -1;
    if (fread(hdr, 1, 2, a->f) != 2)
        goto bad;
    a->count = rd_le16(hdr);
    fseek(a->f, 0, SEEK_END);
    fsize = ftell(a->f);
    if (fsize < 2 + (long)a->count * 27)
        goto bad;

    tab = xmalloc(a->count * 12u);
    names = xmalloc(a->count * 15u);
    fseek(a->f, 2, SEEK_SET);
    if (fread(tab, 12, a->count, a->f) != a->count)
        goto bad;
    fseek(a->f, fsize - (long)a->count * 15, SEEK_SET);
    if (fread(names, 15, a->count, a->f) != a->count)
        goto bad;

    a->ent = xcalloc(a->count, sizeof(AggEntry));
    for (i = 0; i < a->count; i++) {
        AggEntry *e = &a->ent[i];
        memcpy(e->name, names + i * 15, 15);
        e->name[15] = 0;
        e->offset = rd_le32(tab + i * 12 + 4);
        e->size = rd_le32(tab + i * 12 + 8);
        if ((long)e->offset + (long)e->size > fsize)
            goto bad;
    }
    free(tab);
    free(names);
    return 0;
bad:
    fclose(a->f);
    a->f = NULL;
    return -1;
}

void agg_close(Agg *a)
{
    if (a->f)
        fclose(a->f);
    free(a->ent);
    memset(a, 0, sizeof(*a));
}

static int name_eq(const char *x, const char *y)
{
    while (*x && *y) {
        if (toupper((unsigned char)*x) != toupper((unsigned char)*y))
            return 0;
        x++;
        y++;
    }
    return *x == *y;
}

const AggEntry *agg_find(const Agg *a, const char *name)
{
    unsigned i;
    for (i = 0; i < a->count; i++)
        if (name_eq(a->ent[i].name, name))
            return &a->ent[i];
    return NULL;
}

uint8_t *agg_load(const Agg *a, const AggEntry *e)
{
    uint8_t *p = xmalloc(e->size);
    fseek(a->f, (long)e->offset, SEEK_SET);
    if (fread(p, 1, e->size, a->f) != e->size)
        die("read error in AGG entry %s", e->name);
    return p;
}

uint8_t *agg_load_any(Agg *const *aggs, int n, const char *name, size_t *len)
{
    int i;
    for (i = 0; i < n; i++) {
        const AggEntry *e;
        if (!aggs[i] || !aggs[i]->f)
            continue;
        e = agg_find(aggs[i], name);
        if (e) {
            *len = e->size;
            return agg_load(aggs[i], e);
        }
    }
    return NULL;
}
