/* CD music test (src/amiga/cdmusic.c through audio.c): the rig has no ears, so playback is
 * checked by what the player does:
 *   - copied to the hard disk (DIR/cdaudio/NN.h2a, any of the formats): a track starts, its
 *     position advances at Paula's rate, the FIFO never runs dry (no silence inserted), a
 *     looped track goes round, a once-played one ends, an event track gives back the looped
 *     one where it was, the effects keep off the music's channels, the memory comes back;
 *     CPU: a busy loop's rounds per second without music and with it (the interrupt's copying,
 *     the reader's file reads and ADPCM decoding); the reading rate.
 *   - DRIVE: the game CD in a drive (its volume HEROES2): found, PLAY AUDIO MSF, its position
 *     (READ SUB-CHANNEL) advances, a once-played track ends, a looped one starts again.
 * usage: cdatest DIR/A,DRIVE/S,SECONDS/N */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../amiga/assets.h"
#include "../amiga/audio.h"
#include "../amiga/cdmusic.h"
#include "../conv/cdscsi.h"

unsigned long __stack = 65536;

static int fails;

static void check(BOOL ok, const char *what)
{
    Printf("%s %s\n", (ULONG)(ok ? "PASS" : "FAIL"), (ULONG)what);
    if (!ok)
        fails++;
}

static void wait_ms(ULONG ms)
{
    ULONG t0 = now();
    while (us_since(t0) < ms * 1000)
        Delay(1);
}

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

static ULONG spin_n(int s)
{
    ULONG sum = 0;
    int k;
    for (k = 0; k < s; k++)
        sum += spin();
    return sum / (ULONG)s;
}

static void pct(const char *what, ULONG base, ULONG n)
{
    ULONG d = base > n ? base - n : 0;
    ULONG p = base ? d * 1000 / base : 0;
    Printf("cpu  %-34s %5ld k loops/s, %ld.%ld%% of the CPU\n", (ULONG)what, n, p / 10, p % 10);
}

static const char *const codec_name[4] = { "8-bit mono", "8-bit stereo", "ADPCM mono", "ADPCM stereo" };

static void disk_test(const char *dir, int secs, BOOL warm)
{
    const CdmStats *cs = cdm_stats();
    ULONG c0 = AvailMem(MEMF_CHIP), f0 = AvailMem(MEMF_FAST), c1, base, n, p0, p1, t0, us, rb0, rus0, dus0, u0;
    ULONG h[3];
    int i, used01;
    char what[64];

    base = spin_n(secs);
    pct("nothing playing", base, base);
    audio_set_music_source(MUSIC_FROM_DISK);
    check(audio_open(dir), "audio_open");
    check(audio_stats()->cd_tracks, "the CD's music is installed (cdaudio/)");
    c1 = AvailMem(MEMF_CHIP); /* with the effect cache */
    check(audio_music_source() == MUSIC_FROM_DISK, "the music source is the copy");

    t0 = now();
    music_play(MUS_MAINMENU);
    us = us_since(t0);
    check(music_playing() && cdm_disk_playing(), "MAINMENU plays from the copy");
    strcpy(what, codec_name[(cs->codec ? 2 : 0) + (cs->channels == 2)]);
    Printf("disk %s: %ld ms to start; chip %ld bytes (rings), fast %ld KB (FIFO)\n", (ULONG)what, us / 1000, cs->chip, cs->fast / 1024);
    p0 = cdm_disk_pos();
    t0 = now();
    wait_ms(2000);
    p1 = cdm_disk_pos();
    us = us_since(t0);
    Printf("disk position %ld -> %ld in %ld ms: %ld frames/s\n", p0, p1, us / 1000, (ULONG)((p1 - p0) * 1000ULL / (us / 1000)));
    check(p1 > p0 && (p1 - p0) * 1000ULL / (us / 1000) > 21800 && (p1 - p0) * 1000ULL / (us / 1000) < 22300,
          "the position advances at Paula's rate (22030 Hz)");

    /* CPU: the copying interrupt, the reader */
    rb0 = cs->read_bytes, rus0 = cs->read_us, dus0 = cs->decode_us, u0 = cs->underruns;
    t0 = now();
    n = spin_n(secs);
    us = us_since(t0);
    strcpy(what, "music from disk, ");
    strcat(what, codec_name[(cs->codec ? 2 : 0) + (cs->channels == 2)]);
    pct(what, base, n);
    Printf("disk read %ld KB/s (%ld reads in all, worst %ld ms), file reads %ld.%ld%% of the time, ADPCM decoding %ld.%ld%%, "
           "interrupt %ld us per frame\n",
           (cs->read_bytes - rb0) * 1000 / (us / 1000) / 1024, cs->reads, cs->worst_read_us / 1000,
           (cs->read_us - rus0) / (us / 1000) / 10, (cs->read_us - rus0) / (us / 1000) % 10, (cs->decode_us - dus0) / (us / 1000) / 10,
           (cs->decode_us - dus0) / (us / 1000) % 10, cs->vbl_calls ? cs->vbl_us / cs->vbl_calls : 0);
    Printf("disk FIFO at least %ld of 24 blocks; %ld frames of silence for want of data\n", cs->fifo_min, cs->underruns);
    check(cs->underruns == u0 && cs->underruns == 0, "no gaps: the FIFO never ran dry");

    /* effects beside it: channels 2 and 3 only */
    h[0] = sfx_play(M82_PREBATTL, SFX_ANY, SFX_PRI_NORMAL);
    h[1] = sfx_play(M82_ARMGEDN, SFX_LEFT, SFX_PRI_NORMAL);
    h[2] = sfx_play(M82_STORM, SFX_RIGHT, SFX_PRI_NORMAL);
    Printf("sfx  handles %lx %lx %lx (channel = handle & 3)\n", h[0], h[1], h[2]);
    for (i = used01 = 0; i < 3; i++)
        if (h[i] && (h[i] & 3) < 2)
            used01++;
    check((h[0] || h[1] || h[2]) && !used01, "effects play on channels 2 and 3 only");
    for (i = 0; i < 3; i++)
        sfx_stop(h[i]);
    check(music_playing(), "the music goes on beside the effects");

    /* the resume of a looped track */
    p0 = cdm_disk_pos();
    music_restart(MUS_BATTLE1);
    check(music_playing() && cdm_disk_pos() < 22050, "BATTLE1 from its start");
    wait_ms(500);
    music_play(MUS_MAINMENU);
    p1 = cdm_disk_pos();
    Printf("disk MAINMENU left at %ld, resumed at %ld\n", p0, p1);
    check(p1 + 2048 >= p0 && p1 <= p0 + 22050, "MAINMENU resumes where it was left");

    /* an event: once, then MAINMENU again */
    music_play_event(25); /* the CD's track 25 (MUS_DUNGEON...): 2.2 s */
    t0 = now();
    while (us_since(t0) < 8000000 && music_track() == 25 && cdm_disk_playing()) {
        audio_poll();
        Delay(2);
    }
    us = us_since(t0);
    Printf("disk event track: %ld ms, then track %ld\n", us / 1000, (LONG)music_track());
    check(us > 1800000 && us < 3500000 && music_track() == MUS_MAINMENU && music_playing(),
          "an event track plays once (2.2 s), then MAINMENU resumes");

    /* a short track looped goes round */
    music_restart(25);
    wait_ms(5000);
    Printf("disk track 25 looped: position %ld after 5 s (%ld frames), underruns %ld\n", cdm_disk_pos(), cdm_disk_pos(), cs->underruns);
    check(music_playing() && cdm_disk_pos() < 5 * 22050UL, "a looped track goes round");

    /* once */
    music_play_once(25);
    wait_ms(3500);
    audio_poll();
    check(!music_playing(), "a once-played track ends");

    music_play(MUS_LAVA);
    check(music_playing(), "LAVA plays (its own or GRASS)");
    music_stop();
    check(!music_playing() && AvailMem(MEMF_CHIP) == c1, "music_stop frees the rings");
    check(cs->underruns == 0, "no gaps in all of it");
    audio_close();
    Delay(5);
    Printf("disk memory after: chip %ld bytes, fast %ld bytes less\n", (LONG)(c0 - AvailMem(MEMF_CHIP)), (LONG)(f0 - AvailMem(MEMF_FAST)));
    if (!warm) /* the first round: the file system's and the libraries' first allocations */
        check(AvailMem(MEMF_CHIP) == c0 && AvailMem(MEMF_FAST) >= f0, "audio_close gives all memory back (and the reader has ended)");
}

static void drive_test(const char *dir, BOOL warm)
{
    const CdmStats *cs = cdm_stats();
    char dev[40];
    unsigned long unit, l0 = 0, l1 = 0;
    int s0 = 0, s1 = 0;
    CdDrive *d = NULL;
    ULONG c0 = AvailMem(MEMF_CHIP), f0 = AvailMem(MEMF_FAST), t0, us;
    CdToc toc;

    if (cd_find(CDM_VOLUME ":", dev, sizeof dev, &unit)) {
        Printf("drive the volume %s: is on %s unit %ld\n", (ULONG)CDM_VOLUME, (ULONG)dev, unit);
        d = cd_open(dev, unit);
    }
    check(d != NULL, "the game CD's drive is found and opened");
    if (!d)
        return;
    if (!cd_read_toc(d, &toc))
        Printf("drive TOC: tracks %ld..%ld; track 2 at %ld, 42 at %ld..%ld\n", (LONG)toc.first, (LONG)toc.last, toc.start[2], toc.start[42], toc.end[42]);
    else
        Printf("drive TOC failed: %s\n", (ULONG)cd_error(d));

    audio_set_music_source(MUSIC_FROM_DRIVE);
    check(audio_open(dir), "audio_open");
    check(audio_music_source() == MUSIC_FROM_DRIVE, "the music source is the drive");
    Printf("drive %s\n", (ULONG)cdm_drive_name());
    music_play(MUS_MAINMENU);
    check(music_playing() && cdm_drive_playing(), "MAINMENU: PLAY AUDIO MSF accepted");
    wait_ms(300);
    if (cd_status(d, &s0, &l0))
        Printf("drive READ SUB-CHANNEL failed: %s\n", (ULONG)cd_error(d));
    wait_ms(2000);
    cd_status(d, &s1, &l1);
    Printf("drive status $%02lx at %ld, then $%02lx at %ld (2 s: %ld sectors)\n", (ULONG)s0, l0, (ULONG)s1, l1, l1 - l0);
    check(s1 == 0x11 && l1 > l0 + 100 && l1 < l0 + 200 && l0 >= toc.start[42] && l1 < toc.end[42],
          "the drive plays track 42 (MAINMENU) (status playing, 75 sectors a second)");

    music_play_event(25);
    t0 = now();
    while (us_since(t0) < 10000000 && music_track() == 25) {
        audio_poll();
        Delay(5);
    }
    us = us_since(t0);
    cd_status(d, &s1, &l1);
    Printf("drive event track 25: %ld ms, then track %ld at sector %ld (status $%02lx)\n", us / 1000, (LONG)music_track(), l1, (ULONG)s1);
    /* the drive plays the track to the next one's start: with the 2 s gap (track 25: 6 s in the TOC) */
    check(us > (toc.end[25] - toc.start[25]) * 1000000UL / 75 - 500000 && us < (toc.end[25] - toc.start[25]) * 1000000UL / 75 + 1500000 &&
          music_track() == MUS_MAINMENU && l1 > toc.start[42] + 150 && l1 < toc.end[42],
          "an event track plays once, then MAINMENU resumes where it was");

    music_restart(25);
    t0 = now();
    while (us_since(t0) < 7500000) { /* the track is 6 s in the TOC: once round and 1.5 s more */
        audio_poll();
        Delay(5);
    }
    cd_status(d, &s1, &l1);
    Printf("drive track 25 looped, after 7.5 s: status $%02lx at %ld (track %ld..%ld)\n", (ULONG)s1, l1, toc.start[25], toc.end[25]);
    check(music_playing() && s1 == 0x11 && l1 >= toc.start[25] && l1 < toc.end[25], "a looped track starts again");

    music_play_once(25);
    t0 = now();
    while (us_since(t0) < 6000000 && music_playing()) {
        audio_poll();
        Delay(5);
    }
    check(!music_playing(), "a once-played track ends");
    music_play(MUS_GRASS);
    music_stop();
    cd_status(d, &s1, &l1);
    Printf("drive after music_stop: status $%02lx; %ld commands sent\n", (ULONG)s1, cs->drive_cmds);
    check(s1 != 0x11, "music_stop stops the drive");
    audio_close();
    cd_close(d);
    Delay(5);
    Printf("drive memory after: chip %ld bytes, fast %ld bytes less\n", (LONG)(c0 - AvailMem(MEMF_CHIP)), (LONG)(f0 - AvailMem(MEMF_FAST)));
    if (!warm)
        check(AvailMem(MEMF_CHIP) == c0 && AvailMem(MEMF_FAST) == f0, "audio_close gives all memory back");
}

int main(void)
{
    static const char tmpl[] = "DIR/A,DRIVE/S,SECONDS/N";
    LONG args[3] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "cdatest");
        return RETURN_FAIL;
    }
    if (!timer_open()) {
        PutStr("cdatest: no timer\n");
        return RETURN_FAIL;
    }
    /* twice: memory is checked in the second round */
    if (args[1]) {
        PutStr("-- round 1\n");
        drive_test((const char *)args[0], TRUE);
        PutStr("-- round 2\n");
        drive_test((const char *)args[0], FALSE);
    } else {
        PutStr("-- round 1\n");
        disk_test((const char *)args[0], 1, TRUE);
        PutStr("-- round 2\n");
        disk_test((const char *)args[0], args[2] ? (int)*(LONG *)args[2] : 3, FALSE);
        PutStr("-- round 3\n");
        disk_test((const char *)args[0], 1, FALSE);
    }
    Printf("%ld failures\n", (ULONG)fails);
    timer_close();
    FreeArgs(rda);
    return fails ? RETURN_WARN : RETURN_OK;
}
