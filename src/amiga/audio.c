/* Music and sound effects (see audio.h). fheroes2 references: audio/audio_manager.cpp
 * (PlayMusic: the same track is not restarted; PlaySound), agg/mus.cpp, agg/m82.cpp. */
#include "audio.h"

#include <dos/dos.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"
#include "cdmusic.h"

#define __OSCOMPAT
#include "../../third_party/ptplayer/ptplayer.h"

/* src/amiga/ptplayer_os.asm */
extern UBYTE mt_SongPos;
extern UWORD mt_PatternPos;
extern UBYTE mt_SongEnd;
extern UBYTE mt_chan_status[];
#define CHAN_SIZE 76 /* ptplayer's n_sizeof */
#define CHAN(c) ((volatile SfxChanStatus *)(mt_chan_status + (c) * CHAN_SIZE))

#define CUSTOM ((void *)0xDFF000)
#define MAX_CACHED 64
#define MUSIC_CHANNELS 2 /* effects leave the music at least this many channels */

extern struct ExecBase *SysBase;
extern struct Device *TimerBase; /* assets.c timer_open: only for the load times */

static AudioStats st;
static BOOL installed;
static char data_dir[128];
static int sfx_vol = 64, mus_vol = 64;

/* ---------------------------------------------------------------- effects: sfx.bin */

static BPTR sfx_fh;
static ULONG sfx_off[M82_COUNT], sfx_len[M82_COUNT];
static ULONG sfx_budget = AUDIO_SFX_BUDGET;

/* The cache: blocks in one chip RAM area, slot_of[id] = slot + 1. */
static UBYTE *cache_mem;
static ULONG cache_size;
static struct {
    WORD id; /* -1: free slot */
    ULONG off, len, stamp;
} slot[MAX_CACHED];
static UBYTE slot_of[M82_COUNT];
static ULONG stamp;

/* What each channel plays: the cache slot, and a sequence number for the handles. */
static BYTE chan_slot[4] = { -1, -1, -1, -1 };
static ULONG chan_seq[4];

static ULONG time_now(void) { return TimerBase ? now() : 0; }
static ULONG time_us(ULONG t0) { return TimerBase ? us_since(t0) : 0; }

static inline ULONG be32(const UBYTE *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }

static void path_of(char *buf, ULONG size, const char *sub, const char *name)
{
    strncpy(buf, data_dir, size - 1);
    buf[size - 1] = 0;
    if (sub)
        AddPart(buf, sub, size);
    AddPart(buf, name, size);
}

static BOOL sfx_open(void)
{
    static UBYTE hdr[12 + M82_COUNT * 8];
    char path[192];
    UWORD n, i;
    path_of(path, sizeof path, NULL, "sfx.bin");
    if (!(sfx_fh = Open(path, MODE_OLDFILE)))
        return FALSE;
    if (Read(sfx_fh, hdr, sizeof hdr) != sizeof hdr || memcmp(hdr, "H2SX", 4) || be16(hdr + 4) != 1)
        goto bad;
    n = be16(hdr + 6);
    for (i = 0; i < M82_COUNT && i < n; i++) {
        sfx_off[i] = be32(hdr + 12 + i * 8);
        sfx_len[i] = be32(hdr + 16 + i * 8) & ~1UL;
        if (sfx_len[i] > 131070)
            sfx_len[i] = 0;
    }
    /* the cache: one block, so the effects never cut chip RAM into pieces */
    /* no more than leaves the screens their chip RAM (the menus, the castle, the battle) */
    cache_size = AvailMem(MEMF_CHIP);
    cache_size = cache_size > AUDIO_CHIP_RESERVE ? cache_size - AUDIO_CHIP_RESERVE : 0;
    if (cache_size > sfx_budget)
        cache_size = sfx_budget;
    for (cache_size &= ~7UL; cache_size >= 32768; cache_size /= 2)
        if ((cache_mem = AllocMem(cache_size, MEMF_CHIP)))
            break;
    if (!cache_mem)
        goto bad;
    for (i = 0; i < MAX_CACHED; i++)
        slot[i].id = -1;
    st.chip_cache = cache_size;
    Printf("audio: the effects' cache at $%08lx, %ld KB of chip RAM\n", (ULONG)cache_mem, cache_size / 1024);
    return TRUE;
bad:
    Close(sfx_fh);
    sfx_fh = 0;
    cache_size = 0;
    return FALSE;
}

static BOOL slot_busy(int s)
{
    int c;
    for (c = 0; c < 4; c++)
        if (chan_slot[c] == s && CHAN(c)->n_sfxpri)
            return TRUE;
    return FALSE;
}

static void slot_free(int s)
{
    int c;
    slot_of[slot[s].id] = 0;
    st.cache_used -= slot[s].len;
    st.cached--;
    slot[s].id = -1;
    for (c = 0; c < 4; c++)
        if (chan_slot[c] == s)
            chan_slot[c] = -1;
}

/* A gap of len bytes in the cache (first fit), or -1. */
static LONG cache_gap(ULONG len)
{
    static UBYTE order[MAX_CACHED];
    int n = 0, i, j;
    ULONG at = 0;
    for (i = 0; i < MAX_CACHED; i++)
        if (slot[i].id >= 0) {
            for (j = n; j > 0 && slot[order[j - 1]].off > slot[i].off; j--)
                order[j] = order[j - 1];
            order[j] = (UBYTE)i;
            n++;
        }
    for (i = 0; i < n; i++) {
        if (slot[order[i]].off >= at + len)
            return (LONG)at;
        at = slot[order[i]].off + slot[order[i]].len;
    }
    return at + len <= cache_size ? (LONG)at : -1;
}

/* Effect id into the cache; the slot, or -1. */
static int cache_get(int id)
{
    ULONG len = sfx_len[id], t0;
    LONG off = -1;
    int s, i;
    if (slot_of[id]) {
        s = slot_of[id] - 1;
        slot[s].stamp = ++stamp;
        st.hits++;
        return s;
    }
    if (!len || len > cache_size)
        return -1;
    for (s = 0; s < MAX_CACHED && slot[s].id >= 0; s++)
        ;
    while (s == MAX_CACHED || (off = cache_gap(len)) < 0) {
        /* make room: the least recently used effect that is not sounding */
        int lru = -1;
        for (i = 0; i < MAX_CACHED; i++)
            if (slot[i].id >= 0 && !slot_busy(i) && (lru < 0 || slot[i].stamp < slot[lru].stamp))
                lru = i;
        if (lru < 0) {
            st.refused++;
            return -1;
        }
        slot_free(lru);
        st.evictions++;
        if (s == MAX_CACHED)
            s = lru;
    }
    t0 = time_now();
    if (Seek(sfx_fh, (LONG)sfx_off[id], OFFSET_BEGINNING) < 0 || Read(sfx_fh, cache_mem + off, (LONG)len) != (LONG)len) {
        st.refused++;
        return -1;
    }
    t0 = time_us(t0);
    st.loads++;
    st.load_bytes += len;
    st.load_us += t0;
    if (t0 > st.worst_load_us)
        st.worst_load_us = t0;
    slot[s].id = (WORD)id;
    slot[s].off = (ULONG)off;
    slot[s].len = len;
    slot[s].stamp = ++stamp;
    slot_of[id] = (UBYTE)(s + 1);
    st.cache_used += len;
    st.cached++;
    return s;
}

void audio_set_sfx_budget(ULONG bytes) { sfx_budget = bytes; }

BOOL sfx_available(int id) { return st.sfx && id >= 0 && id < M82_COUNT && sfx_len[id] != 0; }

BOOL sfx_preload(int id) { return sfx_available(id) && (slot_of[id] || cache_get(id) >= 0); }

static BOOL music_check(void);
static void cd_stop(void);
void audio_poll(void);

ULONG sfx_play(int id, int channel, int pri)
{
    static SfxStructure fx;
    SfxChanStatus *cs;
    int s, c;
    if (!sfx_available(id) || !sfx_vol)
        return 0;
    audio_poll();
    if ((s = cache_get(id)) < 0)
        return 0;
    if (pri < 1)
        pri = 1;
    if (pri > 127)
        pri = 127;
    if (channel == SFX_LEFT || channel == SFX_RIGHT) {
        /* left: 0 or 3, right: 1 or 2; the free one, else the lower priority */
        int a = channel == SFX_LEFT ? 0 : 1, b = channel == SFX_LEFT ? 3 : 2;
        channel = !CHAN(a)->n_sfxpri ? a : !CHAN(b)->n_sfxpri ? b : CHAN(a)->n_sfxpri <= CHAN(b)->n_sfxpri ? a : b;
    } else if (channel < 0 || channel > 3)
        channel = -1;
    fx.sfx_ptr = cache_mem + slot[s].off;
    fx.sfx_len = (UWORD)(slot[s].len >> 1);
    fx.sfx_per = st.period;
    fx.sfx_vol = (UWORD)sfx_vol;
    fx.sfx_cha = (BYTE)channel;
    fx.sfx_pri = (BYTE)pri;
    if (!(cs = mt_playfx(CUSTOM, &fx)))
        return 0;
    c = cs->n_index & 3;
    if (load_log)
        mem_check("a sound effect started");
    chan_slot[c] = (BYTE)s;
    chan_seq[c]++;
    return (chan_seq[c] << 2) | (ULONG)c;
}

BOOL sfx_playing(ULONG h)
{
    int c = (int)(h & 3);
    return h && installed && chan_seq[c] == (h >> 2) && CHAN(c)->n_sfxpri != 0;
}

void sfx_stop(ULONG h)
{
    if (sfx_playing(h))
        mt_stopfx(CUSTOM, (UBYTE)(h & 3));
}

void sfx_volume(int vol) { sfx_vol = vol < 0 ? 0 : vol > 64 ? 64 : vol; }

/* ---------------------------------------------------------------- music */

/* tracks.txt: per track a module file, or another track (alias + 1 in map_alias). */
static char map_file[MUS_COUNT][32];
static UBYTE map_alias[MUS_COUNT];
static const char *const mus_name[MUS_COUNT] = {
#define MUS_STR(n) #n,
    MUS_LIST(MUS_STR)
#undef MUS_STR
};

static UBYTE *mod_fast, *mod_chip;
static ULONG mod_fast_len, mod_chip_len;
static char mod_file[32];
static int cur_track = MUS_UNUSED;
static BOOL mod_on;
static int cd_on;                 /* MUSIC_FROM_DISK / _DRIVE: the CD's music plays */
static int cd_track = MUS_UNUSED; /* its track (GRASS for a terrain without its own) */
static ULONG cd_resume[MUS_COUNT]; /* where the looped tracks were left */

static int track_by_name(const char *s, int n)
{
    int i, k;
    for (i = 0; i < MUS_COUNT; i++) {
        const char *m = mus_name[i];
        if ((int)strlen(m) != n)
            continue;
        for (k = 0; k < n && m[k] == (s[k] >= 'a' && s[k] <= 'z' ? s[k] - 32 : s[k]); k++)
            ;
        if (k == n)
            return i;
    }
    return -1;
}

static BOOL read_tracks(void)
{
    char path[192], *p, *e;
    ULONG len;
    UBYTE *txt;
    int any = 0;
    strncpy(path, data_dir, sizeof path - 1);
    path[sizeof path - 1] = 0;
    AddPart(path, "music", sizeof path);
    {
        /* load_data prints when the file is missing: check quietly first */
        char f[192];
        BPTR l;
        strcpy(f, path);
        AddPart(f, "tracks.txt", sizeof f);
        if (!(l = Lock(f, ACCESS_READ)))
            return FALSE;
        UnLock(l);
    }
    if (!(txt = load_data(path, "tracks.txt", &len, MEMF_ANY)))
        return FALSE;
    txt[len] = 0;
    for (p = (char *)txt; *p; p = e) {
        char *k, *v, *ke, *ve;
        int t;
        for (e = p; *e && *e != '\n'; e++)
            ;
        if (*e)
            *e++ = 0;
        for (k = p; *k == ' ' || *k == '\t'; k++)
            ;
        if (*k == '#' || *k == ';' || !*k)
            continue;
        for (ke = k; *ke && *ke != '=' && *ke != ' ' && *ke != '\t'; ke++)
            ;
        for (v = ke; *v == ' ' || *v == '\t' || *v == '='; v++)
            ;
        for (ve = v; *ve && *ve != ' ' && *ve != '\t' && *ve != '\r' && *ve != '#'; ve++)
            ;
        if ((t = track_by_name(k, (int)(ke - k))) < 0 || ve == v)
            continue;
        {
            int a = track_by_name(v, (int)(ve - v));
            if (a >= 0)
                map_alias[t] = (UBYTE)(a + 1);
            else if (ve - v < (LONG)sizeof map_file[t]) {
                memcpy(map_file[t], v, ve - v);
                map_file[t][ve - v] = 0;
            }
            any = 1;
        }
    }
    FreeVec(txt);
    return any != 0;
}

/* The module file for a track, following aliases, NULL if none. */
static const char *track_file(int t)
{
    int hops;
    if (t <= MUS_UNUSED || t >= MUS_COUNT)
        return NULL;
    for (hops = 0; hops < 8; hops++) {
        if (map_file[t][0])
            return map_file[t];
        if (!map_alias[t])
            break;
        t = map_alias[t] - 1;
    }
    return NULL;
}

static int pend_track = MUS_UNUSED; /* music_play_async: the track whose module is being read */
static void ld_close(void);

static void mod_free(void)
{
    if (mod_on || mod_fast) {
        mt_Enable = 0;
        mt_end(CUSTOM);
    }
    mod_on = FALSE;
    mt_MusicChannels = 0; /* effects may take all four */
    if (load_log && mod_chip)
        Printf("music: %s freed (%ld KB of chip RAM)\n", (ULONG)(mod_file[0] ? mod_file : "a module being read"), mod_chip_len / 1024);
    if (mod_chip)
        FreeMem(mod_chip, mod_chip_len);
    if (load_log && mod_chip)
        mem_check("the module freed");
    if (mod_fast)
        FreeVec(mod_fast);
    mod_chip = mod_fast = NULL;
    mod_chip_len = mod_fast_len = 0;
    mod_file[0] = 0;
    st.mod_chip = st.mod_fast = 0;
    ld_close();
    pend_track = MUS_UNUSED;
}

/* A once-played song that ended: silence what still rings. */
static BOOL music_check(void)
{
    if (cd_on) {
        if (cd_on == MUSIC_FROM_DISK ? cdm_disk_ended() : cdm_drive_ended()) {
            cd_stop();
            return FALSE;
        }
        return TRUE;
    }
    if (mod_on && !mt_Enable) {
        mt_end(CUSTOM);
        mod_on = FALSE;
        mt_MusicChannels = 0;
    }
    return mod_on;
}

/* Loading a module: mod_begin opens it and takes its memory, mod_step reads the rest in
 * chunks (music_play_async: a few per frame in the frame's spare time, see audio_load_step). */
static BPTR ld_fh;             /* the module being read, 0 if none */
static ULONG ld_done, ld_total, ld_t0; /* bytes of patterns + samples read so far, of; when it began */
static char ld_file[32];
static ULONG ld_chunk_us = 2000; /* the last chunk's reading time */
#define LD_CHUNK 2048

static void ld_close(void)
{
    if (ld_fh)
        Close(ld_fh);
    ld_fh = 0;
    ld_file[0] = 0;
}

/* Load a 4-channel module: header and patterns to fast RAM, the samples to chip RAM. */
static BOOL mod_begin(const char *file)
{
    static UBYTE hdr[1084];
    char path[192];
    BPTR fh;
    LONG size, pat;
    int i, npat = 0;
    ld_t0 = time_now();
    path_of(path, sizeof path, "music", file);
    if (!(fh = Open(path, MODE_OLDFILE)))
        return FALSE;
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size < 1084 + 1024 || Read(fh, hdr, 1084) != 1084)
        goto bad;
    if (memcmp(hdr + 1080, "M.K.", 4) && memcmp(hdr + 1080, "M!K!", 4) && memcmp(hdr + 1080, "FLT4", 4) &&
        memcmp(hdr + 1080, "4CHN", 4))
        goto bad; /* not a 31-sample 4-channel Protracker module */
    for (i = 0; i < 128; i++)
        if (hdr[952 + i] >= npat)
            npat = hdr[952 + i] + 1;
    pat = (LONG)npat * 1024;
    if (1084 + pat > size)
        goto bad;
    mod_fast_len = 1084 + (ULONG)pat;
    mod_chip_len = (ULONG)(size - 1084 - pat);
    if (!mod_chip_len)
        mod_chip_len = 2;
    mod_fast = AllocVec(mod_fast_len, MEMF_ANY);
    /* (not cleared: the samples are read over all of it; clearing 200 KB of chip RAM takes 40 ms) */
    mod_chip = AllocMem(mod_chip_len, MEMF_CHIP | (size - 1084 - pat ? 0 : MEMF_CLEAR));
    if (load_log)
        Printf("music: %s, %ld KB of samples to chip RAM: %s at $%08lx (chip free now %ld KB, largest %ld KB)\n", (ULONG)file,
               mod_chip_len / 1024, (ULONG)(mod_chip && mod_fast ? "loading" : "no room"), (ULONG)mod_chip,
               AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024);
    if (!mod_fast || !mod_chip)
        goto bad;
    CopyMem(hdr, mod_fast, 1084);
    ld_fh = fh;
    ld_done = 0;
    ld_total = (ULONG)size - 1084;
    strcpy(ld_file, file);
    return TRUE;
bad:
    Close(fh);
    mod_free();
    return FALSE;
}

/* The next chunks of the module begun, until it is all read or max_us have passed since t0
 * (~0UL: all of it). 1: complete, 0: more to read, -1: failed (freed). */
static int mod_step(ULONG t0, ULONG max_us)
{
    ULONG pat = mod_fast_len - 1084;
    while (ld_done < ld_total) {
        ULONG n = ld_total - ld_done, c0;
        if (max_us != ~0UL && time_us(t0) + ld_chunk_us > max_us)
            return 0; /* the next chunk would not fit */
        UBYTE *to = ld_done < pat ? mod_fast + 1084 + ld_done : mod_chip + (ld_done - pat);
        if (ld_done < pat && n > pat - ld_done)
            n = pat - ld_done;
        if (n > LD_CHUNK && max_us != ~0UL)
            n = LD_CHUNK; /* (all at once: two reads, as before) */
        c0 = time_now();
        if (Read(ld_fh, to, (LONG)n) != (LONG)n) {
            mod_free();
            return -1;
        }
        if (max_us != ~0UL)
            ld_chunk_us = time_us(c0); /* what the next one will take, about */
        ld_done += n;
    }
    strcpy(mod_file, ld_file);
    ld_close();
    st.mod_chip = mod_chip_len;
    st.mod_fast = mod_fast_len;
    st.mod_load_us = time_us(ld_t0);
    st.mod_loads++;
    return 1;
}

static BOOL mod_load(const char *file)
{
    return mod_begin(file) && mod_step(0, ~0UL) > 0;
}

/* fheroes2 Music::PlaybackMode: RESUME_AND_PLAY_INFINITE, REWIND_AND_PLAY_INFINITE, PLAY_ONCE,
 * and PLAY_ONCE inside an AudioManager::MusicRestorer (the previous track resumes after). */
enum { PM_RESUME, PM_REWIND, PM_ONCE, PM_EVENT };
static int cur_mode;
static int restore_track = MUS_UNUSED;
static UBYTE resume_pos[MUS_COUNT];

static void save_pos(void)
{
    if (mod_on && (cur_mode == PM_RESUME || cur_mode == PM_REWIND) && cur_track > MUS_UNUSED && cur_track < MUS_COUNT)
        resume_pos[cur_track] = mt_SongPos;
    if (cd_on && (cur_mode == PM_RESUME || cur_mode == PM_REWIND) && cd_track > MUS_UNUSED && cd_track < MUS_COUNT)
        cd_resume[cd_track] = cd_on == MUSIC_FROM_DISK ? cdm_disk_pos() : cdm_drive_pos();
}

/* ---- the CD's music (cdmusic.h): copied to the hard disk or played by the drive */

static int mus_src = MUSIC_FROM_MOD; /* asked for (audio_set_music_source) */

static BOOL cd_has(int t)
{
    if (mus_src == MUSIC_FROM_DISK)
        return cdm_disk_has(t);
    if (mus_src == MUSIC_FROM_DRIVE)
        return cdm_drive_open() && cdm_drive_has(t);
    return FALSE;
}

static void cd_stop(void)
{
    if (cd_on == MUSIC_FROM_DISK)
        cdm_disk_stop();
    else if (cd_on == MUSIC_FROM_DRIVE)
        cdm_drive_stop();
    cd_on = 0;
    cd_track = MUS_UNUSED;
}

/* The track from the CD's music if the source has it (a terrain without it: GRASS); FALSE: the
 * modules play it (or nothing). */
static BOOL cd_play_track(int track, int mode, int prev)
{
    int t = track;
    BOOL ok, loop = mode == PM_RESUME || mode == PM_REWIND;
    ULONG from;
    if (mus_src == MUSIC_FROM_MOD || track <= MUS_UNUSED || track >= MUS_COUNT)
        return FALSE;
    if (!cd_has(t) && MUS_IS_TERRAIN(t))
        t = MUS_GRASS;
    if (!cd_has(t))
        return FALSE;
    cur_track = track;
    cur_mode = mode;
    if (cd_on == mus_src && cd_track == t && mode == PM_RESUME)
        return TRUE; /* the same track goes on */
    cd_stop();
    mod_free();
    from = mode == PM_RESUME ? cd_resume[t] : 0;
    ok = mus_src == MUSIC_FROM_DISK ? cdm_disk_play(t, from, loop, mus_vol) : cdm_drive_play(t, from, loop, mus_vol);
    if (!ok)
        return FALSE;
    cd_on = mus_src;
    cd_track = t;
    if (mode == PM_EVENT)
        restore_track = prev;
    return TRUE;
}

/* The module loaded: it plays (as fheroes2's Music::Play would have started it). */
static void mod_start(int track, int mode, int prev)
{
    UBYTE pos = mode == PM_RESUME && track > MUS_UNUSED && track < MUS_COUNT ? resume_pos[track] : 0;
    mt_Enable = 0;
    mt_init(CUSTOM, mod_fast, mod_chip, pos); /* a position past the song's end starts it over */
    mt_mastervol(CUSTOM, (UWORD)mus_vol);
    if (mode == PM_ONCE || mode == PM_EVENT)
        mt_SongEnd = 0xFF; /* mt_init cleared it: stop at the end of the song */
    if (mode == PM_EVENT)
        restore_track = prev;
    mod_on = TRUE;
    mt_MusicChannels = MUSIC_CHANNELS;
    mt_Enable = 1;
}

/* async: a module that is not loaded yet is read by audio_load_step (silence meanwhile). */
static void play_ex(int track, int mode, BOOL async)
{
    const char *file;
    int prev = (mod_on || cd_on) && (cur_mode == PM_RESUME || cur_mode == PM_REWIND) ? cur_track : MUS_UNUSED;
    if (!installed)
        return;
    music_check();
    restore_track = MUS_UNUSED;
    save_pos();
    if (cd_play_track(track, mode, prev))
        return;
    cd_stop();
    file = track_file(track);
    if (!file && MUS_IS_TERRAIN(track))
        file = track_file(MUS_GRASS);
    cur_track = track;
    cur_mode = mode;
    if (!file) {
        mod_free();
        return;
    }
    if (pend_track != MUS_UNUSED && !strcmp(file, ld_file)) { /* being read already */
        char f[32];
        if (async) {
            pend_track = track;
            return;
        }
        strcpy(f, ld_file);
        if (ld_fh ? mod_step(0, ~0UL) <= 0 : (mod_free(), !mod_load(f)))
            return;
    } else if (mod_fast && !strcmp(file, mod_file)) {
        if (mod_on && mode == PM_RESUME) {
            mt_SongEnd = 0; /* the same module goes on */
            return;
        }
    } else {
        mod_free();
        if (async) { /* opened and read by audio_load_step */
            strncpy(ld_file, file, sizeof ld_file - 1);
            ld_file[sizeof ld_file - 1] = 0;
            pend_track = track;
            return;
        }
        if (!mod_load(file))
            return;
    }
    pend_track = MUS_UNUSED;
    mod_start(track, mode, prev);
}

static void play(int track, int mode) { play_ex(track, mode, FALSE); }

void music_play_async(int track) { play_ex(track, PM_RESUME, TRUE); }

BOOL audio_load_step(ULONG t0, ULONG max_us)
{
    int r;
    if (!installed || pend_track == MUS_UNUSED)
        return FALSE;
    if (!ld_fh) {
        char f[32];
        int t = pend_track;
        if (max_us != ~0UL && time_us(t0) + 2 * ld_chunk_us > max_us)
            return TRUE; /* opening it takes about two chunks' time: next frame */
        strcpy(f, ld_file);
        if (!mod_begin(f)) {
            pend_track = MUS_UNUSED;
            ld_file[0] = 0;
            return FALSE;
        }
        pend_track = t;
        if (time_us(t0) >= max_us)
            return TRUE;
    }
    if ((r = mod_step(t0, max_us)) > 0) {
        int t = pend_track;
        pend_track = MUS_UNUSED;
        mod_start(t, PM_RESUME, MUS_UNUSED);
    }
    return r == 0;
}

void music_play(int track) { play(track, PM_RESUME); }
void music_restart(int track) { play(track, PM_REWIND); }
void music_play_once(int track) { play(track, PM_ONCE); }
void music_play_event(int track) { play(track, PM_EVENT); }

void music_stop(void)
{
    if (installed) {
        save_pos();
        cd_stop();
        mod_free();
    }
    restore_track = MUS_UNUSED;
    cur_track = MUS_UNUSED;
}

void music_volume(int vol)
{
    int old = mus_vol;
    mus_vol = vol < 0 ? 0 : vol > 64 ? 64 : vol;
    if (installed)
        mt_mastervol(CUSTOM, (UWORD)mus_vol);
    if (cd_on == MUSIC_FROM_DISK)
        cdm_disk_volume(mus_vol);
    else if (cd_on == MUSIC_FROM_DRIVE && old != mus_vol)
        cdm_drive_volume(mus_vol);
}

void audio_poll(void)
{
    if (installed && !music_check() && restore_track != MUS_UNUSED) {
        int t = restore_track;
        restore_track = MUS_UNUSED;
        play(t, PM_RESUME);
    }
}

BOOL music_playing(void)
{
    audio_poll();
    return installed && music_check();
}
int music_track(void) { return cur_track; }

BOOL music_available(int track)
{
    if (installed && (cd_has(track) || (MUS_IS_TERRAIN(track) && cd_has(MUS_GRASS))))
        return TRUE;
    return st.music && (track_file(track) || (MUS_IS_TERRAIN(track) && track_file(MUS_GRASS)));
}

void audio_set_music_source(int src)
{
    int t = cur_track, mode = cur_mode;
    BOOL was = installed && (mod_on || cd_on);
    if (src < MUSIC_FROM_MOD || src > MUSIC_FROM_DRIVE || src == mus_src)
        return;
    if (installed) {
        save_pos();
        cd_stop();
        mod_free();
    }
    if (mus_src == MUSIC_FROM_DRIVE)
        cdm_drive_close(); /* looked for again next time (the CD may have come) */
    mus_src = src;
    if (was && t != MUS_UNUSED)
        play(t, mode == PM_ONCE || mode == PM_EVENT ? PM_RESUME : mode);
}

int audio_music_source(void)
{
    if (mus_src == MUSIC_FROM_DISK && !cdm_disk_has(MUS_MAINMENU) && !cdm_disk_has(MUS_GRASS))
        return MUSIC_FROM_MOD;
    if (mus_src == MUSIC_FROM_DRIVE && !(cdm_drive_open() && cdm_drive_has(MUS_GRASS)))
        return MUSIC_FROM_MOD;
    return mus_src;
}

/* ---------------------------------------------------------------- open / close */

BOOL audio_open(const char *dir)
{
    if (installed)
        return TRUE;
    memset(&st, 0, sizeof st);
    strncpy(data_dir, dir, sizeof data_dir - 1);
    data_dir[sizeof data_dir - 1] = 0;
    /* Paula's clock is 5 E-clock ticks: 3546895 Hz PAL, 3579545 NTSC */
    st.period = (UWORD)((SysBase->ex_EClockFrequency * 5 + 11025) / 22050);
    st.music = read_tracks();
    st.cd_tracks = cdm_disk_open(data_dir); /* the CD's music copied (any source may play it later) */
    st.sfx = sfx_budget && sfx_open();
    if (!st.music && !st.sfx && !st.cd_tracks && mus_src != MUSIC_FROM_DRIVE)
        return FALSE;
    if (!mt_install()) {
        audio_close();
        return FALSE;
    }
    installed = st.player = TRUE;
    mt_MusicChannels = 0;
    return TRUE;
}

void audio_close(void)
{
    if (installed) {
        cd_stop();
        mod_free();
        mt_end(CUSTOM);
        mt_remove();
    }
    cdm_disk_close();
    cdm_drive_close();
    cd_on = 0;
    memset(cd_resume, 0, sizeof cd_resume);
    installed = FALSE;
    if (cache_mem)
        FreeMem(cache_mem, cache_size);
    cache_mem = NULL;
    cache_size = 0;
    if (sfx_fh)
        Close(sfx_fh);
    sfx_fh = 0;
    memset(slot_of, 0, sizeof slot_of);
    memset(map_file, 0, sizeof map_file);
    memset(map_alias, 0, sizeof map_alias);
    memset(resume_pos, 0, sizeof resume_pos);
    cur_track = MUS_UNUSED;
    restore_track = MUS_UNUSED;
    st.sfx = st.music = st.player = FALSE;
}

const AudioStats *audio_stats(void) { return &st; }
UBYTE audio_song_pos(void) { return mt_SongPos; }
UWORD audio_pattern_pos(void) { return mt_PatternPos; }
BYTE audio_channel_sfx(int ch) { return installed && ch >= 0 && ch < 4 ? (BYTE)CHAN(ch)->n_sfxpri : 0; }

/* ---------------------------------------------------------------- a video's sound */

/* The video player's ring buffer (video.c): looped on channels 0 (left) and 1 (right) as
 * ptplayer looped effects; the music and the effects stop first. */
static BOOL streaming;

BOOL audio_stream_start(UBYTE *chip, ULONG bytes)
{
    static SfxStructure fx;
    int c;
    if (!installed || !sfx_vol || bytes < 4 || bytes > 131070)
        return FALSE;
    music_stop();
    for (c = 0; c < 4; c++) {
        mt_stopfx(CUSTOM, (UBYTE)c);
        chan_slot[c] = -1;
        chan_seq[c]++;
    }
    fx.sfx_ptr = chip;
    fx.sfx_len = (UWORD)(bytes >> 1);
    fx.sfx_per = st.period;
    fx.sfx_vol = (UWORD)sfx_vol;
    fx.sfx_pri = 127;
    for (c = 0; c < 2; c++) {
        fx.sfx_cha = (BYTE)c;
        mt_loopfx(CUSTOM, &fx);
    }
    streaming = TRUE;
    return TRUE;
}

void audio_stream_stop(void)
{
    if (streaming && installed) {
        mt_stopfx(CUSTOM, 0);
        mt_stopfx(CUSTOM, 1);
    }
    streaming = FALSE;
}

ULONG audio_stream_rate(void)
{
    return st.period ? SysBase->ex_EClockFrequency * 5 / st.period : 22050;
}
