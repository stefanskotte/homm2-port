/* Sound test (src/amiga/audio.c, ptplayer): the rig has no ears, so playback is checked by
 * what Paula and the player do:
 *   - music: the song position / pattern line advance, audio DMA is on, the same track is
 *     not reloaded, a terrain without a module falls back on GRASS, the largest module fits;
 *   - effects: a channel takes the effect (its priority is set) and gives it back after the
 *     sample's duration; at most two channels with music, four without; the LRU cache loads
 *     and evicts; load times;
 *   - CPU: a busy loop counts how far it gets in a second without the player, with the idle
 *     player (effects only), with music, with music and effects: the difference is the
 *     interrupts' share of the CPU;
 *   - chip RAM at each step.
 * usage: soundtest DIR/A (the installed data: sfx.bin, music/) */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../amiga/assets.h"
#include "../amiga/audio.h"

unsigned long __stack = 65536;

#define DMACONR (*(volatile UWORD *)0xDFF002)

static int fails;

static void check(BOOL ok, const char *what)
{
    Printf("%s %s\n", (ULONG)(ok ? "PASS" : "FAIL"), (ULONG)what);
    if (!ok)
        fails++;
}

static ULONG chip(void) { return AvailMem(MEMF_CHIP); }

static void wait_ms(ULONG ms)
{
    ULONG t0 = now();
    while (us_since(t0) < ms * 1000)
        Delay(1);
}

/* Busy loop for one second: iterations (in thousands). The loop reads the E-clock only every
 * 1024 rounds, so its own cost is constant. */
static ULONG spin(void)
{
    volatile ULONG n = 0;
    ULONG t0 = now();
    for (;;) {
        n++;
        if (!(n & 1023) && us_since(t0) >= 1000000)
            break;
    }
    return n / 1000;
}

/* The word at $0: ptplayer (NULL_IS_CLEARED) idles the channels on it. */
static UWORD word_at_0(void)
{
    UWORD v;
    __asm volatile("move.w 0.w,%0" : "=d"(v));
    return v;
}

static void pct(const char *what, ULONG base, ULONG n)
{
    ULONG d = base > n ? base - n : 0;
    ULONG p = base ? d * 1000 / base : 0;
    Printf("cpu  %-28s %5ld k loops/s, %ld.%ld%% of the CPU\n", (ULONG)what, n, p / 10, p % 10);
}

/* An effect is taken by a channel and released after about its duration. */
static void test_effect(int id, const char *name, ULONG expect_ms)
{
    char msg[96];
    ULONG h, t0, us, len_ms;
    int k;
    t0 = now();
    h = sfx_play(id, SFX_ANY, SFX_PRI_NORMAL);
    us = us_since(t0);
    if (!h) {
        strcpy(msg, "effect played: ");
        strcat(msg, name);
        check(FALSE, msg);
        return;
    }
    t0 = now();
    for (k = 0; k < 5000 && sfx_playing(h); k++)
        Delay(1);
    len_ms = us_since(t0) / 1000;
    Printf("sfx  %-9s on channel %ld: call %ld us, sounded %ld ms; the sample: %ld ms\n", (ULONG)name, h & 3, us, len_ms,
           expect_ms);
    strcpy(msg, "effect released after its duration: ");
    strcat(msg, name);
    check(len_ms + 60 >= expect_ms && len_ms <= expect_ms + 120, msg);
}

int main(void)
{
    static const char tmpl[] = "DIR/A";
    LONG args[1] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    const AudioStats *st;
    ULONG base, idle, mus, both, c0, c1, t0;
    int i, k, used, maxused;
    UBYTE pos0;
    UWORD line0;
    BOOL moved;
    ULONG h[4];

    if (!rda) {
        PrintFault(IoErr(), "soundtest");
        return RETURN_FAIL;
    }
    if (!timer_open()) {
        PutStr("soundtest: no timer\n");
        return RETURN_FAIL;
    }
    Printf("word at $0: %04lx\n", (ULONG)word_at_0());
    check(word_at_0() == 0, "the word at $0 is zero (the channels idle on it)");
    c0 = chip();
    Printf("chip free %ld KB at the start, fast free %ld KB\n", c0 / 1024, AvailMem(MEMF_FAST) / 1024);

    base = spin();
    pct("no player", base, base);

    t0 = now();
    check(audio_open((const char *)args[0]), "audio_open");
    st = audio_stats();
    Printf("open %ld ms: player %ld, sfx %ld, music %ld; effect cache %ld KB chip; period %ld (22050 Hz)\n",
           us_since(t0) / 1000, (ULONG)st->player, (ULONG)st->sfx, (ULONG)st->music, st->chip_cache / 1024,
           (ULONG)st->period);
    check(st->period == 161 || st->period == 162, "Paula period for 22050 Hz (161 PAL / 162 NTSC)");
    Printf("chip free %ld KB with the player open (-%ld KB)\n", chip() / 1024, (c0 - chip()) / 1024);
    idle = spin();
    pct("player idle (effects only)", base, idle);

    /* ---- music ---- */
    c1 = chip();
    t0 = now();
    music_play(MUS_BATTLE1);
    Printf("music BATTLE1: %ld ms to start; samples %ld KB chip, header+patterns %ld KB fast\n", us_since(t0) / 1000,
           st->mod_chip / 1024, st->mod_fast / 1024);
    check(music_playing(), "music plays");
    pos0 = audio_song_pos();
    line0 = audio_pattern_pos();
    wait_ms(300);
    Printf("     DMACONR %04lx\n", (ULONG)DMACONR);
    check((DMACONR & 0x0200) && (DMACONR & 0x000F), "audio DMA on");
    moved = FALSE;
    for (k = 0; k < 10; k++) {
        UBYTE p = audio_song_pos();
        UWORD l = audio_pattern_pos();
        Printf("     t=%ld ms: song position %ld, pattern line %ld\n", 300 + k * 400UL, (ULONG)p, (ULONG)(l / 16));
        if (p != pos0 || l != line0)
            moved = TRUE;
        wait_ms(400);
    }
    check(moved, "song position advances");
    mus = spin();
    pct("music", base, mus);

    t0 = now();
    music_play(MUS_BATTLE1);
    check(us_since(t0) < 2000 && (audio_song_pos() != 0 || audio_pattern_pos() >= 16 * 8), "the same track goes on (not reloaded)");

    music_play(MUS_SWAMP);
    Printf("music SWAMP (no module: GRASS): %ld ms, samples %ld KB chip\n", st->mod_load_us / 1000, st->mod_chip / 1024);
    check(music_playing() && music_track() == MUS_SWAMP, "a terrain without a module falls back on GRASS");

    music_play(MUS_MAINMENU);
    Printf("music MAINMENU (the largest): %ld ms, samples %ld KB chip, %ld KB fast; chip free %ld KB (player + module: %ld KB)\n",
           st->mod_load_us / 1000, st->mod_chip / 1024, st->mod_fast / 1024, chip() / 1024, (c0 - chip()) / 1024);
    check(music_playing(), "the largest module plays");

    music_play(MUS_BATTLEWIN);
    check(!music_playing(), "a track without a module is silent");
    music_play(MUS_LAVA);
    check(music_playing(), "LAVA plays");

    /* ---- effects with music: at most two channels ---- */
    maxused = 0;
    h[0] = sfx_play(M82_PREBATTL, SFX_ANY, SFX_PRI_NORMAL);
    h[1] = sfx_play(M82_ARMGEDN, SFX_ANY, SFX_PRI_NORMAL);
    h[2] = sfx_play(M82_STORM, SFX_ANY, SFX_PRI_NORMAL);
    h[3] = sfx_play(M82_DRGNATTK, SFX_ANY, SFX_PRI_NORMAL);
    for (k = 0; k < 5; k++) {
        for (i = used = 0; i < 4; i++)
            used += audio_channel_sfx(i) != 0;
        if (used > maxused)
            maxused = used;
        Delay(2);
    }
    Printf("sfx  with music: %ld channels used at most\n", (ULONG)maxused);
    check(maxused >= 1 && maxused <= 2, "effects leave the music two channels");
    both = spin();
    pct("music + effects", base, both);
    for (i = 0; i < 4; i++)
        sfx_stop(h[i]);

    /* ---- effects only ---- */
    music_stop();
    check(!music_playing() && chip() == c1, "music_stop frees the module's chip RAM");
    /* lengths in sfx.bin / 22050 Hz */
    test_effect(M82_PSNTATTK, "PSNTATTK", 811);
    test_effect(M82_ARCHSHOT, "ARCHSHOT", 812);
    test_effect(M82_GOODLUCK, "GOODLUCK", 2036);
    test_effect(M82_WSND11, "WSND11", 759);
    maxused = 0;
    h[0] = sfx_play(M82_GOODLUCK, SFX_ANY, SFX_PRI_NORMAL);
    h[1] = sfx_play(M82_PSNTATTK, SFX_ANY, SFX_PRI_NORMAL);
    h[2] = sfx_play(M82_ARCHSHOT, SFX_LEFT, SFX_PRI_NORMAL);
    h[3] = sfx_play(M82_WSND11, SFX_RIGHT, SFX_PRI_NORMAL);
    Printf("sfx  handles %lx %lx %lx %lx\n", h[0], h[1], h[2], h[3]);
    for (k = 0; k < 5; k++) {
        for (i = used = 0; i < 4; i++)
            used += audio_channel_sfx(i) != 0;
        if (used > maxused)
            maxused = used;
        Delay(2);
    }
    Printf("sfx  without music: %ld channels used at most\n", (ULONG)maxused);
    check(maxused >= 3, "effects use the free channels without music");
    for (i = 0; i < 4; i++)
        sfx_stop(h[i]);
    Delay(2);
    for (i = used = 0; i < 4; i++)
        used += audio_channel_sfx(i) != 0;
    check(used == 0, "sfx_stop frees the channels");

    /* ---- the cache: every monster's sounds, more than fits ---- */
    {
        ULONG ev0 = st->evictions;
        for (i = M82_AELMATTK; i < M82_COUNT; i++)
            if (sfx_preload(i) && !(i % 37))
                Delay(1);
        Printf("cache: %ld loads, %ld KB, avg %ld us, worst %ld us; %ld cached (%ld KB), %ld evictions, %ld refused\n",
               st->loads, st->load_bytes / 1024, st->loads ? st->load_us / st->loads : 0, st->worst_load_us,
               st->cached, st->cache_used / 1024, st->evictions, st->refused);
        check(st->evictions > ev0 && st->cache_used <= st->chip_cache, "the LRU cache evicts and stays in its budget");
        t0 = now();
        h[0] = sfx_play(M82_ZOMBWNCE, SFX_ANY, SFX_PRI_NORMAL); /* just loaded: a hit */
        Printf("sfx  cached effect: %ld us to start\n", us_since(t0));
        sfx_stop(h[0]);
        t0 = now();
        h[0] = sfx_play(M82_AELMATTK, SFX_ANY, SFX_PRI_NORMAL); /* evicted: loaded again */
        Printf("sfx  effect from disk: %ld us to start\n", us_since(t0));
        check(h[0] != 0, "an evicted effect is loaded again");
        Delay(25);
    }

    audio_close();
    Delay(2);
    Printf("chip free %ld KB after audio_close (start: %ld KB)\n", chip() / 1024, c0 / 1024);
    check(chip() == c0, "audio_close gives all chip RAM back");
    Printf("%ld failures\n", (ULONG)fails);
    timer_close();
    FreeArgs(rda);
    return fails ? RETURN_WARN : RETURN_OK;
}
