/*
 * plat_os3.c -- piattaforma AmigaOS 3.x (m68k, bebbo-gcc, bsdsocket.library)
 *
 * Niente startup code: start.s salta a handler_entry(), che prepara SysBase
 * e DOSBase e passa al nucleo.
 *
 * NG-nfs-handler -- LGPL-2.1
 */
#include "config.h"
#include "aros_compat.h"

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>   /* struct DeviceNode */
#include <devices/timer.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <libraries/locale.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/locale.h>
#include <proto/timer.h>
#include <proto/intuition.h>

#include "platform.h"

struct ExecBase   *SysBase;
struct DosLibrary *DOSBase;
#ifdef __MORPHOS__
struct Library    *TimerBase;     /* proto/timer.h di MorphOS */
#else
struct Device     *TimerBase;
#endif

#ifndef PLAT_OWN_ENTRY           /* MorphOS: avvio proprio in plat_mos.c */
int handler_entry(void);          /* chiamata da start.s */

int handler_entry(void)
{
    struct Process *me;

    SysBase = *(struct ExecBase **)4;
    me = (struct Process *)FindTask(NULL);
    DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 39);
    if (!DOSBase) {
        /* senza dos non si puo' rispondere al pacchetto: lo si consuma */
        WaitPort(&me->pr_MsgPort);
        GetMsg(&me->pr_MsgPort);
        return 0;
    }
    handler_main(NULL);
    CloseLibrary((struct Library *)DOSBase);
    return 0;
}
#endif

LONG plat_gmt_offset(void)
{
    LONG off = 0;
    struct Library *LocaleBase = OpenLibrary((CONST_STRPTR)"locale.library", 38);
    if (LocaleBase) {
        struct Locale *loc = OpenLocale(NULL);
        if (loc) {
            off = loc->loc_GMTOffset * 60;      /* minuti a ovest di GMT */
            CloseLocale(loc);
        }
        CloseLibrary(LocaleBase);
    }
    return off;
}

int plat_tz_string(char *buf, int size, char *info, int isize)
{
    (void)buf; (void)size;
    if (isize > 0) info[0] = 0;
    return 0;           /* niente regole dell'ora legale nel sistema */
}

static ULONG    eclock_hz, mono_base;
static uint64_t eclock_base;

static ULONG dos_secs(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return ds.ds_Days * 86400 + ds.ds_Minute * 60 + ds.ds_Tick / TICKS_PER_SECOND;
}

ULONG plat_eclock_open(struct Device *timer)
{
    struct EClockVal ev;
    TimerBase = (void *)timer;
    eclock_hz = TimerBase ? ReadEClock(&ev) : 0;
    /* orologio continuo: ora del DOS adesso + tempo dell'EClock da adesso */
    if (eclock_hz) eclock_base = ((uint64_t)ev.ev_hi << 32) | ev.ev_lo;
    mono_base = dos_secs();
    return eclock_hz;
}

void plat_eclock_close(void)
{
    TimerBase = NULL;
    eclock_hz = 0;
}

ULONG plat_mono_secs(void)
{
    if (TimerBase && eclock_hz) {
        struct EClockVal ev;
        ReadEClock(&ev);
        return mono_base +
               (ULONG)(((((uint64_t)ev.ev_hi << 32) | ev.ev_lo) - eclock_base) / eclock_hz);
    }
    return dos_secs();
}

uint64_t plat_eclock_read(void)
{
    struct EClockVal ev;
    if (!TimerBase) return 0;
    ReadEClock(&ev);
    return ((uint64_t)ev.ev_hi << 32) | ev.ev_lo;
}

int plat_wait(int fd, int events, ULONG *sigs)
{
    fd_set rfds, wfds;
    int rc, revents = 0;

    if (fd < 0) {
        *sigs = Wait(*sigs);
        return 0;
    }
    FD_ZERO(&rfds); FD_ZERO(&wfds);
    if (events & POLLIN)  FD_SET(fd, &rfds);
    if (events & POLLOUT) FD_SET(fd, &wfds);
    rc = WaitSelect(fd + 1, &rfds, &wfds, NULL, NULL, sigs);
    if (rc < 0) { *sigs = 0; return -1; }
    if (rc > 0) {
        if (FD_ISSET(fd, &rfds)) revents |= POLLIN;
        if (FD_ISSET(fd, &wfds)) revents |= POLLOUT;
    }
    return revents;
}

/* OS3: nessun lockhandler; ACTION_DIE con oggetti aperti viene rifiutato */
void *plat_lock_alloc(ULONG size)
{
    return AllocVec(size, MEMF_PUBLIC | MEMF_CLEAR);
}

void plat_lock_free(void *lock)
{
    FreeVec(lock);
}

BOOL plat_collect_ok(void) { return FALSE; }
BOOL plat_collect(LONG type, APTR object) { return FALSE; }

/* OS3: dopo la risposta restano DeleteMsgPort e la distruzione del pool,
 * che non interrompono il Forbid(); poi il processo termina */
void plat_detach(struct DeviceNode *dn, struct MsgPort *port, struct DosPacket *die)
{
    struct Message *m;
    if (die) {
        dn->dn_Task = NULL;
        ReplyPkt(die, DOSTRUE, 0);
    }
    while ((m = GetMsg(port)))
        ReplyPkt((struct DosPacket *)m->mn_Node.ln_Name, DOSFALSE, ERROR_ACTION_NOT_KNOWN);
    DeleteMsgPort(port);
}

/* OS3: l'evento si scrive su input.device (IND_WRITEEVENT) */
/* ----------------------------------------------------------- requester -- */

struct IntuitionBase *IntuitionBase;
static struct Window *req_win;
static struct EasyStruct req_es;

ULONG plat_req_open(const char *title, const char *text, const char *gadgets)
{
    struct Window *w;
    if (req_win) return 1UL << req_win->UserPort->mp_SigBit;
    if (!IntuitionBase)
        IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 37);
    if (!IntuitionBase) return 0;
    req_es.es_StructSize   = sizeof(req_es);
    req_es.es_Flags        = 0;
    req_es.es_Title        = (UBYTE *)title;
    req_es.es_TextFormat   = (UBYTE *)text;
    req_es.es_GadgetFormat = (UBYTE *)gadgets;
    w = BuildEasyRequestArgs(NULL, &req_es, 0, NULL);
    if (!w || w == (struct Window *)1) return 0;    /* 1: nessuna finestra */
    req_win = w;
    return 1UL << w->UserPort->mp_SigBit;
}

int plat_req_poll(void)
{
    LONG r;
    if (!req_win) return -1;
    r = SysReqHandler(req_win, NULL, FALSE);
    if (r == -2) return -1;                         /* ancora nessuna scelta */
    FreeSysRequest(req_win);
    req_win = NULL;
    return r < 0 ? 0 : (int)r;
}

void plat_req_close(void)
{
    if (req_win) { FreeSysRequest(req_win); req_win = NULL; }
}

BOOL plat_lang_it(void)
{
    BOOL it = FALSE;
    struct Library *LocaleBase = OpenLibrary((CONST_STRPTR)"locale.library", 38);
    if (LocaleBase) {
        struct Locale *loc = OpenLocale(NULL);
        if (loc) {
            const char *n = (const char *)loc->loc_LanguageName;
            it = n && (n[0] | 32) == 'i' && (n[1] | 32) == 't' && (n[2] | 32) == 'a';
            CloseLocale(loc);
        }
        CloseLibrary(LocaleBase);
    }
    return it;
}

void plat_disk_event(BOOL inserted)
{
    struct MsgPort  *mp = CreateMsgPort();
    struct IOStdReq *io = mp ? (struct IOStdReq *)CreateIORequest(mp, sizeof(*io)) : NULL;
    struct InputEvent ie;
    UBYTE *p;
    ULONG i;

    if (io && OpenDevice((CONST_STRPTR)"input.device", 0, (struct IORequest *)io, 0) == 0) {
        for (p = (UBYTE *)&ie, i = 0; i < sizeof(ie); i++) p[i] = 0;
        ie.ie_Class   = inserted ? IECLASS_DISKINSERTED : IECLASS_DISKREMOVED;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data    = &ie;
        io->io_Length  = sizeof(ie);
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io) DeleteIORequest((struct IORequest *)io);
    if (mp) DeleteMsgPort(mp);
}

/* ------------------------------------------------ volume nella DosList -- */

BOOL plat_volume_add(struct DosList *vol)
{
    BOOL ok;
    LockDosList(LDF_VOLUMES | LDF_WRITE);
    ok = AddDosEntry(vol) != 0;
    UnLockDosList(LDF_VOLUMES | LDF_WRITE);
    return ok;
}

void plat_volume_remove(struct DosList *vol)
{
    LockDosList(LDF_VOLUMES | LDF_WRITE);
    RemDosEntry(vol);
    UnLockDosList(LDF_VOLUMES | LDF_WRITE);
    FreeDosEntry(vol);
}
