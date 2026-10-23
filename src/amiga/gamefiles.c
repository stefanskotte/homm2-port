/* The game's files on AmigaDOS (see gamefiles.h). */
#include "gamefiles.h"

#include <dos/dos.h>
#include <dos/stdio.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"

static int lower(int ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }

/* Does name end in ext (case-insensitive)? */
static BOOL has_ext(const char *name, const char *ext)
{
    ULONG n = strlen(name), e = strlen(ext), i;
    if (n <= e)
        return FALSE;
    for (i = 0; i < e; i++)
        if (lower((UBYTE)name[n - e + i]) != lower((UBYTE)ext[i]))
            return FALSE;
    return TRUE;
}

int gf_stricmp(const char *a, const char *b)
{
    for (; *a && lower((UBYTE)*a) == lower((UBYTE)*b); a++, b++)
        ;
    return lower((UBYTE)*a) - lower((UBYTE)*b);
}

void gf_join(char *buf, ULONG size, const char *dir, const char *name)
{
    strncpy(buf, dir, size - 1);
    buf[size - 1] = 0;
    AddPart(buf, name, size);
}

BOOL gf_exists(const char *path)
{
    BPTR l = Lock(path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

BOOL gf_make_dir(const char *dir)
{
    BPTR l;
    if (gf_exists(dir))
        return TRUE;
    if (!(l = CreateDir(dir)))
        return FALSE;
    UnLock(l);
    return TRUE;
}

void gf_free(void *list) { FreeVec(list); }

UBYTE *gf_read(const char *path, ULONG *len)
{
    return load_data("", path, len, MEMF_ANY);
}

/* The first bytes of a file. */
static LONG read_head(const char *path, UBYTE *buf, LONG n)
{
    BPTR fh = Open(path, MODE_OLDFILE);
    LONG got;
    if (!fh)
        return -1;
    got = Read(fh, buf, n);
    Close(fh);
    return got;
}

/* Calls fn for every file of dir (Examine / ExNext). */
static void each_file(const char *dir, void (*fn)(void *u, const struct FileInfoBlock *fib), void *u)
{
    BPTR l = Lock(dir, ACCESS_READ);
    struct FileInfoBlock *fib;
    if (!l)
        return;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib) && fib->fib_DirEntryType > 0)
            while (ExNext(l, fib))
                if (fib->fib_DirEntryType < 0)
                    fn(u, fib);
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
}

typedef struct {
    const char *const *names;
    int n, found;
} NameScan;

static void name_file(void *u, const struct FileInfoBlock *fib)
{
    NameScan *s = u;
    int i;
    for (i = 0; i < s->n; i++)
        if (!gf_stricmp((const char *)fib->fib_FileName, s->names[i])) {
            s->found++;
            return;
        }
}

int gf_count_files(const char *dir, const char *const *names, int n)
{
    NameScan s;
    s.names = names, s.n = n, s.found = 0;
    each_file(dir, name_file, &s);
    return s.found;
}

/* ---------------------------------------------------------------- maps */

typedef struct {
    const char *dir;
    BOOL expansion;
    MapListEntry *list;
    int n;
} MapScan;

static void map_file(void *u, const struct FileInfoBlock *fib)
{
    MapScan *s = u;
    static UBYTE hdr[MAPINFO_HEADER];
    char path[256];
    MapListEntry *e;
    BOOL mx2 = has_ext(fib->fib_FileName, ".mx2");
    if (s->n >= GF_MAX_MAPS || strlen(fib->fib_FileName) >= sizeof e->file)
        return;
    if (!has_ext(fib->fib_FileName, ".mp2") && !(mx2 && s->expansion))
        return;
    gf_join(path, sizeof path, s->dir, fib->fib_FileName);
    e = &s->list[s->n];
    if (read_head(path, hdr, MAPINFO_HEADER) != MAPINFO_HEADER || mapinfo_read(hdr, MAPINFO_HEADER, &e->mi) != 0)
        return;
    e->mi.expansion = (uint8_t)mx2;
    strcpy(e->file, fib->fib_FileName);
    s->n++;
}

int gf_scan_maps(const char *dir, BOOL expansion, MapListEntry **out)
{
    MapScan s;
    int i, j;
    *out = NULL;
    s.dir = dir;
    s.expansion = expansion;
    s.n = 0;
    if (!(s.list = AllocVec(GF_MAX_MAPS * sizeof(MapListEntry), MEMF_ANY | MEMF_CLEAR)))
        return 0;
    each_file(dir, map_file, &s);
    /* insertion sort by name: a few hundred at most */
    for (i = 1; i < s.n; i++) {
        static MapListEntry t;
        t = s.list[i];
        for (j = i; j > 0 && mapinfo_compare(&s.list[j - 1], &t) > 0; j--)
            s.list[j] = s.list[j - 1];
        s.list[j] = t;
    }
    if (!s.n) {
        FreeVec(s.list);
        return 0;
    }
    *out = s.list;
    return s.n;
}

/* ---------------------------------------------------------------- saves */

typedef struct {
    const char *dir, *maps_dir;
    SaveListEntry *list;
    ULONG *stamp; /* per entry: minutes since 1978, for the order */
    int n;
} SaveScan;

/* Days since 1 January 1978 to a date (AmigaDOS DateStamp). */
static void civil(LONG days, UWORD *y, UWORD *m, UWORD *d)
{
    static const UBYTE ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    UWORD yr = 1978, mo = 0;
    for (;;) {
        LONG n = (yr % 4 == 0 && (yr % 100 != 0 || yr % 400 == 0)) ? 366 : 365;
        if (days < n)
            break;
        days -= n;
        yr++;
    }
    for (; mo < 12; mo++) {
        LONG n = ml[mo] + (mo == 1 && yr % 4 == 0 && (yr % 100 != 0 || yr % 400 == 0));
        if (days < n)
            break;
        days -= n;
    }
    *y = yr, *m = (UWORD)(mo + 1), *d = (UWORD)(days + 1);
}

static void save_file(void *u, const struct FileInfoBlock *fib)
{
    SaveScan *s = u;
    char path[256];
    SaveListEntry *e;
    SaveInfo *si;
    UBYTE *data;
    ULONG len, n = strlen(fib->fib_FileName);
    if (s->n >= GF_MAX_SAVES || !has_ext(fib->fib_FileName, GF_SAVE_EXT) || n >= sizeof e->file ||
        n - 4 >= sizeof e->stem)
        return;
    gf_join(path, sizeof path, s->dir, fib->fib_FileName);
    if (!(data = gf_read(path, &len)))
        return;
    si = AllocVec(sizeof *si, MEMF_ANY);
    e = &s->list[s->n];
    memset(e, 0, sizeof *e);
    if (si && save_peek(data, len, si) == SAVE_OK) {
        static UBYTE hdr[MAPINFO_HEADER];
        static MapInfo mi;
        char mp[256];
        strcpy(e->file, fib->fib_FileName);
        memcpy(e->stem, fib->fib_FileName, n - 4);
        e->stem[n - 4] = 0;
        e->day = si->day;
        e->hot_seat = (UBYTE)si->hot_seat;
        e->campaign = (UBYTE)si->campaign;
        /* the map's name from its header, when the map is in the maps drawer */
        gf_join(mp, sizeof mp, s->maps_dir, FilePart(si->name));
        if (read_head(mp, hdr, MAPINFO_HEADER) == MAPINFO_HEADER && mapinfo_read(hdr, MAPINFO_HEADER, &mi) == 0)
            strcpy(e->map, mi.name);
        else {
            strncpy(e->map, FilePart(si->name), sizeof e->map - 1);
            e->map[sizeof e->map - 1] = 0;
        }
        civil(fib->fib_Date.ds_Days, &e->year, &e->month, &e->mday);
        e->hour = (UWORD)(fib->fib_Date.ds_Minute / 60);
        e->minute = (UWORD)(fib->fib_Date.ds_Minute % 60);
        s->stamp[s->n] = (ULONG)fib->fib_Date.ds_Days * 1440 + fib->fib_Date.ds_Minute;
        s->n++;
    }
    FreeVec(si);
    FreeVec(data);
}

int gf_scan_saves(const char *dir, const char *maps_dir, SaveListEntry **out)
{
    SaveScan s;
    int i, j;
    *out = NULL;
    s.dir = dir;
    s.maps_dir = maps_dir;
    s.n = 0;
    s.list = AllocVec(GF_MAX_SAVES * sizeof(SaveListEntry), MEMF_ANY | MEMF_CLEAR);
    s.stamp = AllocVec(GF_MAX_SAVES * sizeof(ULONG), MEMF_ANY | MEMF_CLEAR);
    if (s.list && s.stamp) {
        each_file(dir, save_file, &s);
        /* newest first (fheroes2 SaveFileSortingMethod::TIMESTAMP), then by name */
        for (i = 1; i < s.n; i++) {
            static SaveListEntry t;
            ULONG ts = s.stamp[i];
            t = s.list[i];
            for (j = i; j > 0 && (s.stamp[j - 1] < ts || (s.stamp[j - 1] == ts && strcmp(s.list[j - 1].stem, t.stem) > 0)); j--)
                s.list[j] = s.list[j - 1], s.stamp[j] = s.stamp[j - 1];
            s.list[j] = t, s.stamp[j] = ts;
        }
    }
    FreeVec(s.stamp);
    if (!s.n) {
        FreeVec(s.list);
        return 0;
    }
    *out = s.list;
    return s.n;
}

/* ---------------------------------------------------------------- writing */

typedef struct {
    BPTR fh;
    ULONG bytes;
} Stream;

static int stream_write(void *user, const uint8_t *data, uint32_t len)
{
    Stream *s = user;
    if (Write(s->fh, (APTR)data, (LONG)len) != (LONG)len)
        return 1;
    s->bytes += len;
    return 0;
}

int gf_write_save(const char *path, const World *w, const Fog *fog, const SaveMapFile *map)
{
    Stream s;
    int e;
    s.bytes = 0;
    if (!(s.fh = Open(path, MODE_NEWFILE)))
        return SAVE_ERR_IO;
    SetVBuf(s.fh, NULL, BUF_FULL, 8192);
    e = save_write(w, fog, map, stream_write, &s);
    if (!Close(s.fh) && e == SAVE_OK)
        e = SAVE_ERR_IO;
    if (e != SAVE_OK)
        DeleteFile(path);
    return e;
}

void gf_default_save_name(char *buf, ULONG size, const char *map_name, unsigned day)
{
    ULONG n = 0;
    const char *p;
    for (p = map_name; *p && n + 6 < size; p++) {
        UBYTE c = (UBYTE)*p;
        if (c > 127)
            buf[n++] = '!';
        else if (c < 32 || c == 127)
            continue;
        else if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '!')
            buf[n++] = (char)c;
        else
            buf[n++] = '_';
    }
    if (!n) {
        strncpy(buf, "newgame", size - 6);
        n = strlen(buf);
    }
    if (n + 6 <= size) {
        buf[n++] = '_';
        buf[n++] = (char)('0' + day / 1000 % 10);
        buf[n++] = (char)('0' + day / 100 % 10);
        buf[n++] = (char)('0' + day / 10 % 10);
        buf[n++] = (char)('0' + day % 10);
    }
    buf[n] = 0;
}
