/* The CD drive through HD_SCSICMD (see cdscsi.h). */
#include "cdscsi.h"

#ifndef __amigaos__

int cd_find(const char *spec, char *dev, int devlen, unsigned long *unit)
{
    (void)spec, (void)dev, (void)devlen, (void)unit;
    return 0;
}
CdDrive *cd_open(const char *dev, unsigned long unit)
{
    (void)dev, (void)unit;
    return 0;
}
void cd_close(CdDrive *d) { (void)d; }
int cd_read_toc(CdDrive *d, CdToc *toc)
{
    (void)d, (void)toc;
    return -1;
}
int cd_read_audio(CdDrive *d, unsigned long lba, unsigned n, unsigned char *buf)
{
    (void)d, (void)lba, (void)n, (void)buf;
    return -1;
}
int cd_play(CdDrive *d, unsigned long lba, unsigned long end)
{
    (void)d, (void)lba, (void)end;
    return -1;
}
int cd_stop(CdDrive *d)
{
    (void)d;
    return -1;
}
int cd_status(CdDrive *d, int *st, unsigned long *lba)
{
    (void)d, (void)st, (void)lba;
    return -1;
}
int cd_set_volume(CdDrive *d, int vol)
{
    (void)d, (void)vol;
    return -1;
}
const char *cd_error(CdDrive *d)
{
    (void)d;
    return "no CD drive on this system";
}

#else

#include <devices/scsidisk.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define BUF_SIZE (27 * CD_SECTOR) /* 63504: the most one command reads */

struct CdDrive {
    struct MsgPort *port;
    struct IOStdReq *io;
    struct SCSICmd cmd;
    UBYTE cdb[12];
    UBYTE sense[32];
    UBYTE *buf; /* for the device: public memory, word aligned */
    int read_mode; /* 0: READ CD, 1: READ CD-DA (0xD8), 2: READ(10) at 2352 bytes, -1: none works */
    BOOL block_2352; /* the drive's block size was set to 2352 (read_mode 2) */
    char err[64];
};

static int bstr_copy(char *dst, int len, BPTR b)
{
    const UBYTE *s = BADDR(b);
    int n = s ? s[0] : 0;
    if (n >= len)
        n = len - 1;
    if (s)
        memcpy(dst, s + 1, n);
    dst[n] = 0;
    return n;
}

/* The exec device and unit behind a DOS device node. */
static int from_node(struct DosList *dl, char *dev, int devlen, unsigned long *unit)
{
    struct FileSysStartupMsg *fssm;
    ULONG st = (ULONG)dl->dol_misc.dol_handler.dol_Startup;
    if (st < 64 || (st & 0xC0000000UL))
        return 0; /* a number, not a startup message (e.g. the RAM disk) */
    fssm = BADDR(st);
    if (!fssm || !fssm->fssm_Device || TypeOfMem(fssm) == 0)
        return 0;
    if (!bstr_copy(dev, devlen, fssm->fssm_Device))
        return 0;
    *unit = fssm->fssm_Unit;
    return 1;
}

int cd_find(const char *spec, char *dev, int devlen, unsigned long *unit)
{
    char name[64];
    const char *c = strchr(spec, ':');
    struct DosList *dl, *e;
    struct MsgPort *task = NULL;
    int n = c ? (int)(c - spec) : (int)strlen(spec), ok = 0;
    if (n <= 0 || n >= (int)sizeof name)
        return 0;
    memcpy(name, spec, n);
    name[n] = 0;
    /* "x.device:unit" */
    if (n > 7 && !strcmp(name + n - 7, ".device")) {
        LONG u = 0;
        if (c && c[1])
            StrToLong((STRPTR)c + 1, &u);
        if (n >= devlen)
            return 0;
        strcpy(dev, name);
        *unit = (unsigned long)u;
        return 1;
    }
    /* a DOS device of that name */
    dl = LockDosList(LDF_DEVICES | LDF_VOLUMES | LDF_READ);
    if ((e = FindDosEntry(dl, (STRPTR)name, LDF_DEVICES)))
        ok = from_node(e, dev, devlen, unit);
    else if ((e = FindDosEntry(dl, (STRPTR)name, LDF_VOLUMES)) && (task = e->dol_Task)) {
        /* a volume: the device whose handler has it mounted */
        e = dl;
        while (!ok && (e = NextDosEntry(e, LDF_DEVICES)))
            if (e->dol_Task == task)
                ok = from_node(e, dev, devlen, unit);
    }
    UnLockDosList(LDF_DEVICES | LDF_VOLUMES | LDF_READ);
    return ok;
}

CdDrive *cd_open(const char *dev, unsigned long unit)
{
    CdDrive *d = AllocVec(sizeof *d, MEMF_PUBLIC | MEMF_CLEAR);
    if (!d)
        return NULL;
    d->port = CreateMsgPort();
    d->io = d->port ? (struct IOStdReq *)CreateIORequest(d->port, sizeof(struct IOStdReq)) : NULL;
    if (!d->io || OpenDevice((STRPTR)dev, unit, (struct IORequest *)d->io, 0)) {
        if (d->io)
            DeleteIORequest((struct IORequest *)d->io);
        if (d->port)
            DeleteMsgPort(d->port);
        FreeVec(d);
        return NULL;
    }
    if (!(d->buf = AllocVec(BUF_SIZE, MEMF_PUBLIC))) {
        CloseDevice((struct IORequest *)d->io);
        DeleteIORequest((struct IORequest *)d->io);
        DeleteMsgPort(d->port);
        FreeVec(d);
        return NULL;
    }
    return d;
}

static int scsi(CdDrive *d, int len, void *data, ULONG dlen, BOOL read)
{
    struct SCSICmd *c = &d->cmd;
    memset(c, 0, sizeof *c);
    c->scsi_Data = (UWORD *)data;
    c->scsi_Length = dlen;
    c->scsi_Command = d->cdb;
    c->scsi_CmdLength = (UWORD)len;
    c->scsi_Flags = (UBYTE)((read ? SCSIF_READ : SCSIF_WRITE) | SCSIF_AUTOSENSE);
    c->scsi_SenseData = d->sense;
    c->scsi_SenseLength = sizeof d->sense;
    memset(d->sense, 0, sizeof d->sense);
    d->io->io_Command = HD_SCSICMD;
    d->io->io_Data = c;
    d->io->io_Length = sizeof *c;
    if (DoIO((struct IORequest *)d->io) || c->scsi_Status) {
        ULONG k = c->scsi_SenseActual >= 14 ? d->sense[2] & 15 : 0, asc = c->scsi_SenseActual >= 14 ? d->sense[12] : 0;
        /* snprintf is not in every libnix build the converter links with */
        char *p = d->err;
        const char *hx = "0123456789ABCDEF";
        strcpy(p, "command $");
        p += strlen(p);
        *p++ = hx[d->cdb[0] >> 4], *p++ = hx[d->cdb[0] & 15];
        strcpy(p, ": error ");
        p += strlen(p);
        *p++ = (char)('0' + (UBYTE)d->io->io_Error / 100 % 10), *p++ = (char)('0' + (UBYTE)d->io->io_Error / 10 % 10),
        *p++ = (char)('0' + (UBYTE)d->io->io_Error % 10);
        strcpy(p, ", sense $");
        p += strlen(p);
        *p++ = hx[k], *p++ = '/', *p++ = hx[asc >> 4], *p++ = hx[asc & 15];
        *p = 0;
        return -1;
    }
    return 0;
}

static void cdb_clear(CdDrive *d, UBYTE op)
{
    memset(d->cdb, 0, sizeof d->cdb);
    d->cdb[0] = op;
}

static void put32(UBYTE *p, ULONG v) { p[0] = (UBYTE)(v >> 24), p[1] = (UBYTE)(v >> 16), p[2] = (UBYTE)(v >> 8), p[3] = (UBYTE)v; }
static ULONG get32(const UBYTE *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }

/* MODE SELECT(10) with a block descriptor: the block size (2048 or 2352) and its density code. */
static int set_block(CdDrive *d, ULONG size, UBYTE density)
{
    UBYTE *m = d->buf;
    memset(m, 0, 16);
    m[7] = 8; /* block descriptor length */
    m[8] = density;
    put32(m + 12, size); /* a reserved byte (the size's top byte: 0), then 3 bytes of block length */
    cdb_clear(d, 0x55);
    d->cdb[1] = 0x10; /* PF */
    d->cdb[8] = 16;
    return scsi(d, 10, m, 16, FALSE);
}

void cd_close(CdDrive *d)
{
    if (!d)
        return;
    if (d->block_2352)
        set_block(d, 2048, 0);
    CloseDevice((struct IORequest *)d->io);
    DeleteIORequest((struct IORequest *)d->io);
    DeleteMsgPort(d->port);
    FreeVec(d->buf);
    FreeVec(d);
}

int cd_read_toc(CdDrive *d, CdToc *toc)
{
    UBYTE *r = d->buf;
    int n, i, len;
    memset(toc, 0, sizeof *toc);
    cdb_clear(d, 0x43);
    d->cdb[7] = 804 >> 8, d->cdb[8] = 804 & 255;
    memset(r, 0, 804);
    if (scsi(d, 10, r, 804, TRUE))
        return -1;
    len = (r[0] << 8 | r[1]) + 2;
    if (len > 804)
        len = 804;
    toc->first = r[2], toc->last = r[3];
    if (toc->first < 1 || toc->last >= CD_MAX_TRACKS || toc->first > toc->last)
        return -1;
    n = (len - 4) / 8;
    for (i = 0; i < n; i++) {
        const UBYTE *t = r + 4 + i * 8;
        int no = t[2];
        ULONG lba = get32(t + 4);
        if (no == 0xAA)
            no = toc->last + 1; /* the lead-out ends the last track */
        if (no < 1 || no >= CD_MAX_TRACKS)
            continue;
        toc->start[no] = lba;
        if (no <= toc->last)
            toc->audio[no] = !(t[1] & 4);
    }
    for (i = toc->first; i <= toc->last; i++)
        toc->end[i] = toc->start[i + 1 < CD_MAX_TRACKS ? i + 1 : i];
    return 0;
}

int cd_read_audio(CdDrive *d, unsigned long lba, unsigned n, unsigned char *buf)
{
    ULONG bytes = (ULONG)n * CD_SECTOR;
    int m;
    if (n > BUF_SIZE / CD_SECTOR)
        return -1;
    for (m = d->read_mode < 0 ? 3 : d->read_mode; m < 3; m++) {
        int len = m == 2 ? 10 : 12;
        if (m == 0) { /* READ CD: CD-DA sectors, the user data */
            cdb_clear(d, 0xBE);
            d->cdb[1] = 1 << 2;
            put32(d->cdb + 2, lba);
            d->cdb[6] = (UBYTE)(n >> 16), d->cdb[7] = (UBYTE)(n >> 8), d->cdb[8] = (UBYTE)n;
            d->cdb[9] = 0x10;
        } else if (m == 1) { /* READ CD-DA (NEC, Plextor, Sony) */
            cdb_clear(d, 0xD8);
            put32(d->cdb + 2, lba);
            put32(d->cdb + 6, n);
        } else { /* READ(10) with 2352 byte blocks (Toshiba and the older SCSI-2 drives) */
            if (!d->block_2352) {
                if (set_block(d, 2352, 0x82) && set_block(d, 2352, 0))
                    continue;
                d->block_2352 = TRUE;
            }
            cdb_clear(d, 0x28);
            put32(d->cdb + 2, lba);
            d->cdb[7] = (UBYTE)(n >> 8), d->cdb[8] = (UBYTE)n;
        }
        if (!scsi(d, len, d->buf, bytes, TRUE) && d->cmd.scsi_Actual == bytes) {
            d->read_mode = m;
            CopyMem(d->buf, buf, bytes);
            return 0;
        }
        if (d->read_mode == m && m >= 0)
            return -1; /* worked before: a read error, not a missing command */
    }
    d->read_mode = -1;
    return -1;
}

static void msf(UBYTE *p, ULONG lba)
{
    lba += 150;
    p[0] = (UBYTE)(lba / (60 * 75));
    p[1] = (UBYTE)(lba / 75 % 60);
    p[2] = (UBYTE)(lba % 75);
}

int cd_play(CdDrive *d, unsigned long lba, unsigned long end)
{
    cdb_clear(d, 0x47);
    msf(d->cdb + 3, lba);
    msf(d->cdb + 6, end);
    return scsi(d, 10, NULL, 0, TRUE);
}

int cd_stop(CdDrive *d)
{
    cdb_clear(d, 0x4E);
    if (!scsi(d, 10, NULL, 0, TRUE))
        return 0;
    cdb_clear(d, 0x4B); /* PAUSE */
    return scsi(d, 10, NULL, 0, TRUE);
}

int cd_status(CdDrive *d, int *st, unsigned long *lba)
{
    UBYTE *r = d->buf;
    cdb_clear(d, 0x42);
    d->cdb[2] = 0x40; /* SubQ */
    d->cdb[3] = 1;    /* the current position */
    d->cdb[8] = 16;
    memset(r, 0, 16);
    if (scsi(d, 10, r, 16, TRUE))
        return -1;
    if (st)
        *st = r[1];
    if (lba)
        *lba = get32(r + 8);
    return 0;
}

int cd_set_volume(CdDrive *d, int vol)
{
    UBYTE *m = d->buf;
    int len;
    if (vol < 0)
        vol = 0;
    if (vol > 255)
        vol = 255;
    cdb_clear(d, 0x5A); /* MODE SENSE(10), page 0x0E */
    d->cdb[2] = 0x0E;
    d->cdb[8] = 32;
    memset(m, 0, 32);
    if (scsi(d, 10, m, 32, TRUE))
        return -1;
    len = 8 + (m[6] << 8 | m[7]); /* the page after the header and the block descriptors */
    if (len + 16 > 32 || (m[len] & 0x3F) != 0x0E)
        return -1;
    m[len + 9] = (UBYTE)vol;  /* port 0 */
    m[len + 11] = (UBYTE)vol; /* port 1 */
    m[0] = m[1] = 0;
    m[len] &= 0x3F;
    /* MODE SELECT(10): the header, no block descriptors, the page */
    CopyMem(m + len, m + 8, 16);
    m[6] = m[7] = 0;
    cdb_clear(d, 0x55);
    d->cdb[1] = 0x10;
    d->cdb[8] = 24;
    return scsi(d, 10, m, 24, FALSE);
}

const char *cd_error(CdDrive *d) { return d ? d->err : "no drive"; }

#endif
