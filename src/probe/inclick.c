/* Test rig helper: click the mouse at a screen position, through input.device as if the
 * user had (for driving the Installer and other requesters in unattended tests).
 *
 * usage: inclick X/N/A,Y/N/A,WAIT/N,KEY/N
 *   X, Y   position on the frontmost screen, in its pixels
 *   WAIT   seconds to wait first (default 0)
 *   KEY    instead of the click: this raw key code pressed and let go (to the active window) */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <exec/io.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;

static void send(struct IOStdReq *io, struct InputEvent *ev)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = ev;
    io->io_Length = sizeof *ev;
    DoIO((struct IORequest *)io);
}

int main(void)
{
    static const char tmpl[] = "X/N/A,Y/N/A,WAIT/N,KEY/N";
    LONG args[4] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    struct MsgPort *port;
    struct IOStdReq *io;
    struct InputEvent ev;
    struct IEPointerPixel pp;
    int rc = RETURN_FAIL;

    if (!rda) {
        PrintFault(IoErr(), "inclick");
        return RETURN_FAIL;
    }
    if (args[2])
        Delay(*(LONG *)args[2] * 50);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    port = CreateMsgPort();
    io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof *io) : NULL;
    if (IntuitionBase && io && args[3] && OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0) {
        memset(&ev, 0, sizeof ev);
        ev.ie_Class = IECLASS_RAWKEY;
        ev.ie_Code = (UWORD) * (LONG *)args[3];
        send(io, &ev);
        Delay(5);
        ev.ie_Code |= IECODE_UP_PREFIX;
        send(io, &ev);
        CloseDevice((struct IORequest *)io);
        rc = RETURN_OK;
    } else if (IntuitionBase && io && OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0) {
        /* Move the pointer there: a pixel position on the frontmost screen. */
        memset(&ev, 0, sizeof ev);
        memset(&pp, 0, sizeof pp);
        pp.iepp_Screen = IntuitionBase->FirstScreen;
        pp.iepp_Position.X = (WORD) * (LONG *)args[0];
        pp.iepp_Position.Y = (WORD) * (LONG *)args[1];
        ev.ie_Class = IECLASS_NEWPOINTERPOS;
        ev.ie_SubClass = IESUBCLASS_PIXEL;
        ev.ie_EventAddress = &pp;
        send(io, &ev);
        Delay(10);
        /* Left button down, then up. */
        memset(&ev, 0, sizeof ev);
        ev.ie_Class = IECLASS_RAWMOUSE;
        ev.ie_Code = IECODE_LBUTTON;
        send(io, &ev);
        Delay(5);
        ev.ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX;
        send(io, &ev);
        CloseDevice((struct IORequest *)io);
        rc = RETURN_OK;
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    FreeArgs(rda);
    return rc;
}
