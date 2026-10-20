/* Dumps the copper list graphics.library builds for the game's screen mode, so the
 * engine's own copper list can start from the same DIW/DDF/FMODE/BPLCON values. */
#include <exec/types.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

extern struct GfxBase *GfxBase;

static void dump(BPTR fh, const char *name, struct cprlist *c)
{
    UWORD *p;
    LONG i;
    FPrintf(fh, "%s (%ld words)\n", (ULONG)name, c ? (LONG)c->MaxCount : 0);
    if (!c)
        return;
    p = c->start;
    for (i = 0; i < 8000; i += 2) {
        FPrintf(fh, "%04lx %04lx\n", (ULONG)p[i], (ULONG)p[i + 1]);
        if (p[i] == 0xFFFF && p[i + 1] == 0xFFFE)
            break;
    }
}

int main(int argc, char **argv)
{
    struct Screen *s;
    BPTR fh = Open(argc > 1 ? argv[1] : "copdump.txt", MODE_NEWFILE);
    if (!fh)
        return 20;
    s = OpenScreenTags(NULL, SA_DisplayID, PAL_MONITOR_ID | HIRESLACE_KEY, SA_Width, 640, SA_Height, 480, SA_Depth, 8,
                       SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE, TAG_END);
    if (s) {
        struct View *v;
        Delay(25);
        v = GfxBase->ActiView;
        FPrintf(fh, "planes %08lx %08lx bpr %ld\n", (ULONG)s->RastPort.BitMap->Planes[0],
                (ULONG)s->RastPort.BitMap->Planes[1], (LONG)s->RastPort.BitMap->BytesPerRow);
        dump(fh, "LOF", v->LOFCprList);
        dump(fh, "SHF", v->SHFCprList);
        CloseScreen(s);
    }
    Close(fh);
    return 0;
}
