/* loadbench: the game rules' map load (world_load) and computer players' turns timed on the
 * Amiga without the game's display (the CPU's own figures, to compare with the game's bench.txt
 * lines and with the host).
 *   loadbench MAPS/M [LOADS/N] [DAYS/N]
 * Each map is loaded LOADS times (default 3), then a game is played DAYS days (default 3) by
 * computer players only (ai_kingdom_turn with the stand-in battles), every turn timed. Times
 * come from timer.device's EClock. */
#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <string.h>

#include "../game/ai.h"
#include "../game/world.h"

unsigned long __stack = 65536;

struct Device *TimerBase;
static struct TimeRequest tr;
static ULONG eclock_hz;

static ULONG ticks(void)
{
    struct EClockVal ev;
    eclock_hz = ReadEClock(&ev);
    return ev.ev_lo;
}

static ULONG ms_since(ULONG t0)
{
    return (ULONG)((unsigned long long)(ticks() - t0) * 1000ULL / eclock_hz);
}

static UBYTE *read_file(const char *path, ULONG *len)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    UBYTE *buf = NULL;
    LONG n;
    if (!fh)
        return NULL;
    Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    if (n > 0 && (buf = AllocVec((ULONG)n, MEMF_ANY)) && Read(fh, buf, n) != n) {
        FreeVec(buf);
        buf = NULL;
    }
    Close(fh);
    *len = (ULONG)n;
    return buf;
}

int main(void)
{
    static World w;
    LONG args[3] = { 0, 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR) "MAPS/M/A,LOADS/N,DAYS/N", args, NULL);
    STRPTR *maps;
    LONG loads, days;
    if (!rd) {
        PutStr("usage: loadbench MAPS/M [LOADS/N] [DAYS/N]\n");
        return 20;
    }
    maps = (STRPTR *)args[0];
    loads = args[1] ? *(LONG *)args[1] : 3;
    days = args[2] ? *(LONG *)args[2] : 3;
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0)) {
        PutStr("loadbench: no timer.device\n");
        FreeArgs(rd);
        return 20;
    }
    TimerBase = tr.tr_node.io_Device;
    for (; *maps; maps++) {
        ULONG flen, t0, total = 0, best = ~0UL, nlen = (ULONG)strlen((const char *)*maps);
        UBYTE *data = read_file((const char *)*maps, &flen);
        int expansion = nlen > 2 && ((*maps)[nlen - 2] | 0x20) == 'x', k, day, c; /* .MX2 */
        if (!data) {
            Printf("%s: cannot read\n", (ULONG)*maps);
            continue;
        }
        for (k = 0; k < loads; k++) {
            ULONG ms;
            t0 = ticks();
            if (world_load(&w, data, (size_t)flen, expansion, 0x2F6B1D3u) != 0) {
                Printf("%s: world_load failed\n", (ULONG)*maps);
                break;
            }
            ms = ms_since(t0);
            total += ms;
            if (ms < best)
                best = ms;
            if (k + 1 < loads)
                world_free(&w);
        }
        Printf("%s: %ldx%ld, world_load %ld ms (best of %ld, average %ld ms)\n", (ULONG)*maps, (LONG)w.map.w, (LONG)w.map.h, best,
               loads, total / (ULONG)(loads ? loads : 1));
        for (c = 0; c < 6; c++)
            w.kingdoms[c].control = CONTROL_AI;
        w.human = 6;
        for (day = 0; day < days; day++) {
            Printf("  day %ld:", (LONG)w.day);
            for (c = 0; c < 6; c++)
                if (w.kingdoms[c].playing) {
                    static AiHooks hk;
                    memset(&hk, 0, sizeof hk);
                    hk.battle = ai_battle_standin;
                    t0 = ticks();
                    ai_kingdom_turn(&w, (uint8_t)c, &hk);
                    Printf(" %ld", ms_since(t0));
                }
            world_new_day(&w);
            PutStr(" ms\n");
        }
        ai_release();
        world_free(&w);
        FreeVec(data);
    }
    CloseDevice((struct IORequest *)&tr);
    FreeArgs(rd);
    return 0;
}
