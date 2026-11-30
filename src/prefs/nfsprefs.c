/*
 * NFSPrefs -- create, mount and unmount NG-nfs-handler volumes
 *
 * One 68k binary (68020+) for AmigaOS 3.x, AmigaOS 4.1 (emulation),
 * MorphOS (Trance) and AROS 68k. GadTools interface.
 *
 *   - lists the NFS mountlists in DEVS:DOSDrivers and SYS:Storage/DOSDrivers
 *     (Handler = L:nfs-handler) and the NFS devices mounted without a file
 *   - edits them in a form (main window + "Advanced" window)
 *   - Save: writes the mountlist in DEVS:DOSDrivers when "Mount at boot"
 *     is on, otherwise in SYS:Storage/DOSDrivers; a new mountlist gets the
 *     icon of src/prefs/mountlist.info (built into the program)
 *   - Mount: writes the form to T:NFSPrefs/<device> and runs C:Mount on it,
 *     so a volume can be mounted without saving it
 *   - Unmount: C:Dismount on AmigaOS 4.1, NFSDismount elsewhere
 *
 * Options are always written in the Startup string of the file, never as
 * icon tooltypes.
 *
 * License: LGPL-2.1
 * Copyright (C) 2026 VagaPPC (Benedetto Lorello)
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <clib/alib_protos.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <string.h>
#include <stdio.h>

#ifndef IPTR
#define IPTR ULONG
#endif

static const char verstag[] __attribute__((used)) =
    "$VER: NFSPrefs 0.1 (30.11.2026)";

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase       *GfxBase;
struct Library       *GadToolsBase;

/* ---------------------------------------------------------------- system -- */

enum { SYS_OS3, SYS_OS4, SYS_MOS, SYS_AROS };
static int sysid;
static const char *sysname[] = { "AmigaOS 3.x", "AmigaOS 4.1", "MorphOS", "AROS 68k" };

#define DIR_BOOT    "DEVS:DOSDrivers"
#define DIR_STORAGE "SYS:Storage/DOSDrivers"
#define TMP_DIR     "T:NFSPrefs"
#define TMP_OUT     "T:NFSPrefs.out"

/* no "please insert volume" requesters while probing */
static APTR req_off(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;
    return old;
}

static void req_on(APTR old)
{
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = old;
}

static BOOL exists(const char *path)
{
    APTR old = req_off();
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    req_on(old);
    if (!l) return FALSE;
    UnLock(l);
    return TRUE;
}

/* same detection as the Installer script */
static int detect_system(void)
{
    struct Library *aros = OpenLibrary((STRPTR)"aros.library", 0);
    if (aros) { CloseLibrary(aros); return SYS_AROS; }
    if (SysBase->LibNode.lib_Version >= 50)
        return exists("MOSSYS:") ? SYS_MOS : SYS_OS4;
    return SYS_OS3;
}

/* --------------------------------------------------------------- strings -- */

static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static BOOL ieq(const char *a, const char *b)
{
    while (*a && lc((UBYTE)*a) == lc((UBYTE)*b)) a++, b++;
    return *a == 0 && *b == 0;
}

static BOOL icontains(const char *s, const char *sub)
{
    size_t n = strlen(sub);
    for (; *s; s++) {
        size_t i;
        for (i = 0; i < n && lc((UBYTE)s[i]) == lc((UBYTE)sub[i]); i++) ;
        if (i == n) return TRUE;
    }
    return FALSE;
}

static void scopy(char *d, const char *s, size_t n)
{
    if (!n) return;
    while (--n && *s) *d++ = *s++;
    *d = 0;
}

static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

static void cat(char *d, size_t n, const char *s)
{
    size_t l = strlen(d);
    if (l < n) scopy(d + l, s, n - l);
}

/* ---------------------------------------------------------------- config -- */

#define SLEN 16

typedef struct {
    char server[128], export_[256], volume[32];
    char uid[SLEN], gid[SLEN], timeout[SLEN], rsize[SLEN], wsize[SLEN];
    char par[SLEN], notifypoll[SLEN], umask[SLEN];
    char stack[SLEN], pri[SLEN];
    char log[128], extra[256];
    int  sync, case_, charset;      /* 0 = default (not written) */
    BOOL ro;
} Config;

static const char *sync_lab[]    = { "Default (NO)", "YES", "NO", NULL };
static const char *case_lab[]    = { "Default (INSENSITIVE)", "INSENSITIVE", "SENSITIVE", NULL };
static const char *charset_lab[] = { "Default (LATIN1)", "LATIN1", "RAW", NULL };

static int pick(const char *v, const char **lab)
{
    int i;
    for (i = 1; lab[i]; i++) if (ieq(v, lab[i])) return i;
    return -1;
}

typedef struct {
    struct Node node;
    char   label[160];
    char   dev[32];
    char   path[160];           /* "" = mounted, no file */
    BOOL   boot, mounted;
    Config cfg;
} Entry;

#define MAXENT 64
static Entry  ent[MAXENT];
static int    nent;
static struct List entlist;

static void default_config(Config *c)
{
    memset(c, 0, sizeof(*c));
}

/* Startup string: KEY=VALUE tokens, READONLY switch, unknown tokens kept */
static void parse_startup(char *s, Config *c)
{
    char *tok[64];
    int n = 0, i;

    while (*s && n < 64) {
        while (*s == ' ' || *s == '\t' || *s == '"') s++;
        if (!*s) break;
        tok[n++] = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '"') s++;
        if (*s) *s++ = 0;
    }
    for (i = 0; i < n; i++) {
        char *k = tok[i], *v = strchr(k, '=');
        int x;
        if (v) *v++ = 0;
        if (ieq(k, "READONLY")) { c->ro = !(v && ieq(v, "NO")); continue; }
        if (!v) {
            /* "KEY VALUE" without '=' (ReadArgs accepts it) */
            static const char *keys[] = { "SERVER", "EXPORT", "VOLUME", "UID", "GID",
                "TIMEOUT", "RSIZE", "CHARSET", "LOG", "CASE", "WSIZE", "SYNC", "UMASK",
                "PAR", "NOTIFYPOLL", NULL };
            int j;
            for (j = 0; keys[j] && !ieq(k, keys[j]); j++) ;
            if (keys[j] && i + 1 < n) v = tok[++i];
        }
        if (!v) { if (c->extra[0]) cat(c->extra, sizeof(c->extra), " ");
                  cat(c->extra, sizeof(c->extra), k); continue; }
        if      (ieq(k, "SERVER"))     scopy(c->server, v, sizeof(c->server));
        else if (ieq(k, "EXPORT"))     scopy(c->export_, v, sizeof(c->export_));
        else if (ieq(k, "VOLUME"))     scopy(c->volume, v, sizeof(c->volume));
        else if (ieq(k, "UID"))        scopy(c->uid, v, SLEN);
        else if (ieq(k, "GID"))        scopy(c->gid, v, SLEN);
        else if (ieq(k, "TIMEOUT"))    scopy(c->timeout, v, SLEN);
        else if (ieq(k, "RSIZE"))      scopy(c->rsize, v, SLEN);
        else if (ieq(k, "WSIZE"))      scopy(c->wsize, v, SLEN);
        else if (ieq(k, "PAR"))        scopy(c->par, v, SLEN);
        else if (ieq(k, "NOTIFYPOLL")) scopy(c->notifypoll, v, SLEN);
        else if (ieq(k, "UMASK"))      scopy(c->umask, v, SLEN);
        else if (ieq(k, "LOG"))        scopy(c->log, v, sizeof(c->log));
        else if (ieq(k, "SYNC")    && (x = pick(v, sync_lab)) > 0)    c->sync = x;
        else if (ieq(k, "CASE")    && (x = pick(v, case_lab)) > 0)    c->case_ = x;
        else if (ieq(k, "CHARSET") && (x = pick(v, charset_lab)) > 0) c->charset = x;
        else {
            if (c->extra[0]) cat(c->extra, sizeof(c->extra), " ");
            cat(c->extra, sizeof(c->extra), k);
            cat(c->extra, sizeof(c->extra), "=");
            cat(c->extra, sizeof(c->extra), v);
        }
    }
}

/* DOSDrivers file: comments, KEY = VALUE lines. FALSE if not nfs-handler. */
static BOOL parse_mountlist(char *buf, Config *c)
{
    char *s = buf, *d = buf, *line, *next;
    BOOL nfs = FALSE;

    /* strip comments */
    while (*s) {
        if (s[0] == '/' && s[1] == '*') {
            s += 2;
            while (*s && !(s[0] == '*' && s[1] == '/')) s++;
            if (*s) s += 2;
        } else *d++ = *s++;
    }
    *d = 0;

    for (line = buf; line && *line; line = next) {
        char *k, *v, *eq;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        k = trim(line);
        v = trim(eq + 1);
        if (ieq(k, "Handler")) {
            if (icontains(v, "nfs-handler")) nfs = TRUE;
        } else if (ieq(k, "StackSize")) {
            scopy(c->stack, v, SLEN);
        } else if (ieq(k, "Priority")) {
            scopy(c->pri, v, SLEN);
        } else if (ieq(k, "Startup")) {
            char *q;
            if (*v == '"') { v++; if ((q = strchr(v, '"'))) *q = 0; }
            parse_startup(v, c);
        }
    }
    return nfs;
}

static void add_opt(char *d, size_t n, const char *key, const char *val)
{
    if (!val || !*val) return;
    if (d[0]) cat(d, n, " ");
    cat(d, n, key);
    cat(d, n, "=");
    cat(d, n, val);
}

static void make_startup(const Config *c, char *d, size_t n)
{
    d[0] = 0;
    add_opt(d, n, "SERVER", c->server);
    add_opt(d, n, "EXPORT", c->export_);
    add_opt(d, n, "VOLUME", c->volume);
    add_opt(d, n, "UID", c->uid);
    add_opt(d, n, "GID", c->gid);
    add_opt(d, n, "TIMEOUT", c->timeout);
    add_opt(d, n, "RSIZE", c->rsize);
    add_opt(d, n, "WSIZE", c->wsize);
    add_opt(d, n, "PAR", c->par);
    add_opt(d, n, "NOTIFYPOLL", c->notifypoll);
    add_opt(d, n, "UMASK", c->umask);
    if (c->sync)    add_opt(d, n, "SYNC", sync_lab[c->sync]);
    if (c->case_)   add_opt(d, n, "CASE", case_lab[c->case_]);
    if (c->charset) add_opt(d, n, "CHARSET", charset_lab[c->charset]);
    add_opt(d, n, "LOG", c->log);
    if (c->ro) { if (d[0]) cat(d, n, " "); cat(d, n, "READONLY"); }
    if (c->extra[0]) { if (d[0]) cat(d, n, " "); cat(d, n, c->extra); }
}

static const char *default_stack(void)
{
    return (sysid == SYS_OS4 || sysid == SYS_MOS) ? "65536" : "32768";
}

/* write the mountlist; returns NULL or an error message */
static const char *write_mountlist(const char *path, const Config *c)
{
    static char text[1024];
    char st[600];
    BPTR fh;
    LONG len;

    make_startup(c, st, sizeof(st));
    sprintf(text,
        "/* NG-nfs-handler mountlist, written by NFSPrefs (%s).\n"
        " * Mount it with \"Mount <device>:\" or by double-clicking its icon.\n"
        " * The Startup string MUST stay inside double quotes.\n"
        " * All options: see the NG-nfs-handler documentation.\n"
        " */\n"
        "Handler   = L:nfs-handler\n"
        "StackSize = %s\n"
        "Priority  = %s\n"
        "GlobVec   = -1\n"
        "Activate  = 1\n"
        "Startup   = \"%s\"\n",
        sysname[sysid], c->stack[0] ? c->stack : default_stack(),
        c->pri[0] ? c->pri : "5", st);
    if (!(fh = Open((STRPTR)path, MODE_NEWFILE))) return "Cannot write the mountlist";
    len = strlen(text);
    if (Write(fh, text, len) != len) { Close(fh); return "Error writing the mountlist"; }
    Close(fh);
    return NULL;
}

/* --------------------------------------------------------------- scanning -- */

static BOOL dev_mounted(const char *dev)
{
    struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
    BOOL found = FindDosEntry(dl, (STRPTR)dev, LDF_DEVICES) != NULL;
    UnLockDosList(LDF_DEVICES | LDF_READ);
    return found;
}

static Entry *find_dev(const char *dev)
{
    int i;
    for (i = 0; i < nent; i++) if (ieq(ent[i].dev, dev)) return &ent[i];
    return NULL;
}

static void scan_dir(const char *dir, BOOL boot)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    static char buf[4096];
    APTR old = req_off();
    BPTR l = Lock((STRPTR)dir, ACCESS_READ);

    if (l && Examine(l, &fib) && fib.fib_DirEntryType > 0) {
        while (nent < MAXENT && ExNext(l, &fib)) {
            Entry *e = &ent[nent];
            BPTR fh;
            LONG n;
            size_t nl = strlen(fib.fib_FileName);
            if (fib.fib_DirEntryType > 0) continue;
            if (nl > 5 && ieq(fib.fib_FileName + nl - 5, ".info")) continue;
            if (fib.fib_Size <= 0 || fib.fib_Size >= (LONG)sizeof(buf)) continue;
            if (nl >= sizeof(e->dev)) continue;
            memset(e, 0, sizeof(*e));
            sprintf(e->path, "%s/%s", dir, fib.fib_FileName);
            if (!(fh = Open((STRPTR)e->path, MODE_OLDFILE))) continue;
            n = Read(fh, buf, sizeof(buf) - 1);
            Close(fh);
            if (n <= 0) continue;
            buf[n] = 0;
            if (!parse_mountlist(buf, &e->cfg)) continue;
            scopy(e->dev, fib.fib_FileName, sizeof(e->dev));
            e->boot = boot;
            nent++;
        }
    }
    if (l) UnLock(l);
    req_on(old);
}

static void bstr_copy(BSTR b, char *d, size_t n)
{
    UBYTE *p = BADDR(b);
    size_t len;
    d[0] = 0;
    if (!p) return;
    len = p[0];
    if (len >= n) len = n - 1;
    memcpy(d, p + 1, len);
    d[len] = 0;
}

/* NFS devices mounted without a file (e.g. with Mount from NFSPrefs) */
static void scan_doslist(void)
{
    struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
    char name[32], handler[64];

    while ((dl = NextDosEntry(dl, LDF_DEVICES)) && nent < MAXENT) {
        bstr_copy(dl->dol_misc.dol_handler.dol_Handler, handler, sizeof(handler));
        if (!icontains(handler, "nfs-handler")) continue;
        bstr_copy(dl->dol_Name, name, sizeof(name));
        if (!name[0] || find_dev(name)) continue;
        memset(&ent[nent], 0, sizeof(Entry));
        scopy(ent[nent].dev, name, sizeof(ent[nent].dev));
        nent++;
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);
}

static void rescan(void)
{
    int i;
    nent = 0;
    scan_dir(DIR_BOOT, TRUE);
    scan_dir(DIR_STORAGE, FALSE);
    scan_doslist();
    NewList(&entlist);
    for (i = 0; i < nent; i++) {
        Entry *e = &ent[i];
        e->mounted = dev_mounted(e->dev);
        if (e->path[0])
            sprintf(e->label, "%-6s %-7s %-4s %.60s:%.70s", e->dev,
                    e->mounted ? "mounted" : "", e->boot ? "boot" : "",
                    e->cfg.server[0] ? e->cfg.server : "?", e->cfg.export_);
        else
            sprintf(e->label, "%-6s %-7s      (not saved)", e->dev, "mounted");
        e->node.ln_Name = e->label;
        AddTail(&entlist, &e->node);
    }
}

/* ---------------------------------------------------------------- GUI ---- */

static struct Screen   *scr;
static APTR             vi;
static struct TextAttr *tattr;
static struct TextAttr  topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
static UWORD            fh, cw;        /* font height, char width */
static struct Window   *win;
static struct Gadget   *glist;

enum {
    G_LIST, G_NEW, G_MOUNT, G_UNMOUNT, G_DELETE,
    G_DEVICE, G_SERVER, G_EXPORT, G_VOLUME, G_RO, G_BOOT,
    G_SAVE, G_ADV, G_QUIT, G_MAX
};
static struct Gadget *gad[G_MAX];

static int    sel = -1;            /* selected entry, -1 = new */
static Config cur;                 /* advanced fields live here */

static LONG ask(const char *gadgets, const char *text)
{
    struct EasyStruct es;
    APTR args[1];
    es.es_StructSize   = sizeof(es);
    es.es_Flags        = 0;
    es.es_Title        = (UBYTE *)"NFSPrefs";
    es.es_TextFormat   = (UBYTE *)"%s";
    es.es_GadgetFormat = (UBYTE *)gadgets;
    args[0] = (APTR)text;
    return EasyRequestArgs(win, &es, NULL, args);
}

static void busy(BOOL on)
{
    if (!win || IntuitionBase->LibNode.lib_Version < 39) return;
    if (on) SetWindowPointer(win, WA_BusyPointer, TRUE, TAG_END);
    else    SetWindowPointer(win, TAG_END);
}

static const char *sget(int id)
{
    return (const char *)((struct StringInfo *)gad[id]->SpecialInfo)->Buffer;
}

static void sset(struct Window *w, struct Gadget *g, const char *s)
{
    GT_SetGadgetAttrs(g, w, NULL, GTST_String, (IPTR)s, TAG_END);
}

static BOOL cget(struct Gadget *g) { return (g->Flags & GFLG_SELECTED) != 0; }

static void cset(struct Window *w, struct Gadget *g, BOOL on)
{
    GT_SetGadgetAttrs(g, w, NULL, GTCB_Checked, on, TAG_END);
}

static void set_buttons(void)
{
    GT_SetGadgetAttrs(gad[G_DELETE], win, NULL, GA_Disabled,
                      sel < 0 || !ent[sel].path[0], TAG_END);
}

static void form_load(const char *dev, const Config *c, BOOL boot)
{
    cur = *c;
    sset(win, gad[G_DEVICE], dev);
    sset(win, gad[G_SERVER], c->server);
    sset(win, gad[G_EXPORT], c->export_);
    sset(win, gad[G_VOLUME], c->volume);
    cset(win, gad[G_RO], c->ro);
    cset(win, gad[G_BOOT], boot);
    set_buttons();
}

static void form_read(char *dev, BOOL *boot)
{
    scopy(dev, trim((char *)sget(G_DEVICE)), 32);
    if (strchr(dev, ':')) *strchr(dev, ':') = 0;
    scopy(cur.server, trim((char *)sget(G_SERVER)), sizeof(cur.server));
    scopy(cur.export_, trim((char *)sget(G_EXPORT)), sizeof(cur.export_));
    scopy(cur.volume, trim((char *)sget(G_VOLUME)), sizeof(cur.volume));
    cur.ro = cget(gad[G_RO]);
    *boot = cget(gad[G_BOOT]);
}

static void free_dev(char *d)
{
    int i;
    for (i = 0; i < 100; i++) {
        sprintf(d, "NFS%d", i);
        if (!find_dev(d) && !dev_mounted(d)) return;
    }
}

static void list_refresh(const char *keep_dev)
{
    int i;
    GT_SetGadgetAttrs(gad[G_LIST], win, NULL, GTLV_Labels, ~0UL, TAG_END);
    rescan();
    sel = -1;
    if (keep_dev)
        for (i = 0; i < nent; i++) if (ieq(ent[i].dev, keep_dev)) { sel = i; break; }
    GT_SetGadgetAttrs(gad[G_LIST], win, NULL, GTLV_Labels, (IPTR)&entlist,
                      GTLV_Selected, sel < 0 ? ~0UL : (ULONG)sel, TAG_END);
    set_buttons();
}

/* ------------------------------------------------------------- validation -- */

static BOOL plain(const char *s)
{
    for (; *s; s++) if (*s == ' ' || *s == '"' || *s == '\t' || *s == '=') return FALSE;
    return TRUE;
}

static BOOL num_ok(const char *s, BOOL neg, BOOL octal)
{
    if (!*s) return TRUE;
    if (neg && *s == '-') s++;
    if (!*s) return FALSE;
    for (; *s; s++)
        if (*s < '0' || *s > (octal ? '7' : '9')) return FALSE;
    return TRUE;
}

static const char *validate(const char *dev, const Config *c)
{
    static char msg[200];
    char st[600];
    const char *p;

    if (!dev[0]) return "Enter a device name (for example NFS0).";
    for (p = dev; *p; p++)
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
              (*p >= '0' && *p <= '9') || *p == '-' || *p == '_'))
            return "The device name may contain only letters, digits, '-' and '_'.";
    if (!c->server[0]) return "Enter the NFS server (name or IP address).";
    if (!c->export_[0]) return "Enter the export path (for example /export/amiga).";
    if (!plain(c->server) || !plain(c->export_) || !plain(c->volume) || !plain(c->log))
        return "Server, export, volume and log file cannot contain spaces,\n"
               "quotes or '='.";
    if (!num_ok(c->uid, FALSE, FALSE) || !num_ok(c->gid, FALSE, FALSE) ||
        !num_ok(c->timeout, FALSE, FALSE) || !num_ok(c->rsize, FALSE, FALSE) ||
        !num_ok(c->wsize, FALSE, FALSE) || !num_ok(c->par, FALSE, FALSE) ||
        !num_ok(c->notifypoll, FALSE, FALSE) || !num_ok(c->stack, FALSE, FALSE) ||
        !num_ok(c->pri, TRUE, FALSE))
        return "Advanced options: numbers only (or empty for the default).";
    if (!num_ok(c->umask, FALSE, TRUE)) return "UMASK is an octal number (for example 022).";
    make_startup(c, st, sizeof(st));
    if (strlen(st) > 500) {
        sprintf(msg, "The options are too long (%ld characters, at most 500).",
                (long)strlen(st));
        return msg;
    }
    return NULL;
}

/* ------------------------------------------------------------- commands -- */

static char cmdout[512];

/* runs a command, output in cmdout; returns its return code (-1 = not run) */
static LONG run_cmd(const char *cmd)
{
    BPTR in, out;
    LONG rc, n;

    cmdout[0] = 0;
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    out = Open((STRPTR)TMP_OUT, MODE_NEWFILE);
    if (!in || !out) {
        if (in) Close(in);
        if (out) Close(out);
        return -1;
    }
    rc = SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out,
                    NP_StackSize, 16384, TAG_END);
    Close(in);
    Close(out);
    if ((out = Open((STRPTR)TMP_OUT, MODE_OLDFILE))) {
        n = Read(out, cmdout, sizeof(cmdout) - 1);
        cmdout[n > 0 ? n : 0] = 0;
        Close(out);
    }
    DeleteFile((STRPTR)TMP_OUT);
    return rc;
}

static void report(const char *what, LONG rc)
{
    static char msg[700];
    if (rc == -1)
        sprintf(msg, "%s: could not run the command.", what);
    else
        sprintf(msg, "%s failed (return code %ld).\n\n%s", what, (long)rc,
                cmdout[0] ? cmdout : "");
    ask("OK", msg);
}

static void do_mount(void)
{
    static char path[64], cmd[128];
    const char *err;
    char dev[32];
    BOOL boot;
    LONG rc;

    form_read(dev, &boot);
    if ((err = validate(dev, &cur))) { ask("OK", err); return; }
    if (dev_mounted(dev)) { ask("OK", "This device is already mounted."); return; }
    if (!exists(TMP_DIR)) {
        BPTR l = CreateDir((STRPTR)TMP_DIR);
        if (l) UnLock(l);
    }
    sprintf(path, TMP_DIR "/%s", dev);
    if ((err = write_mountlist(path, &cur))) { ask("OK", err); return; }
    busy(TRUE);
    sprintf(cmd, "C:Mount \"%s\"", path);
    rc = run_cmd(cmd);
    DeleteFile((STRPTR)path);
    list_refresh(dev);
    busy(FALSE);
    if (rc != 0 || !dev_mounted(dev)) report("Mount", rc);
}

static void do_unmount(void)
{
    static char cmd[128];
    char dev[32];
    BOOL boot;
    LONG rc;

    form_read(dev, &boot);
    if (!dev[0] || !dev_mounted(dev)) { ask("OK", "This device is not mounted."); return; }
    if (sysid == SYS_OS4) sprintf(cmd, "C:Dismount %s:", dev);
    else                  sprintf(cmd, "NFSDismount %s:", dev);
    busy(TRUE);
    rc = run_cmd(cmd);
    list_refresh(dev);
    busy(FALSE);
    if (rc != 0) report(sysid == SYS_OS4 ? "Dismount" : "NFSDismount", rc);
}

static BOOL make_dir(const char *path)
{
    BPTR l;
    if (exists(path)) return TRUE;
    if (!(l = CreateDir((STRPTR)path))) return FALSE;
    UnLock(l);
    return TRUE;
}

/* default icon of the mountlists: src/prefs/mountlist.info, built in
 * (mountlist_icon.h is generated by the Makefile) */
#include "mountlist_icon.h"

static void new_icon(const char *path)
{
    static UBYTE icon[sizeof(mountlist_info)];
    char info[170];
    BPTR fh;

    sprintf(info, "%s.info", path);
    memcpy(icon, mountlist_info, sizeof(icon));
    /* no fixed position: Workbench places the icon (do_CurrentX/Y) */
    icon[58] = icon[62] = 0x80;
    icon[59] = icon[60] = icon[61] = icon[63] = icon[64] = icon[65] = 0;
    if (!(fh = Open((STRPTR)info, MODE_NEWFILE))) return;
    if (Write(fh, icon, sizeof(icon)) != (LONG)sizeof(icon)) {
        Close(fh);
        DeleteFile((STRPTR)info);
        return;
    }
    Close(fh);
}

static void do_save(void)
{
    static char path[160], info[170], oinfo[170], msg[300];
    const char *err;
    char dev[32];
    BOOL boot, moved = FALSE;
    const char *old = (sel >= 0 && ent[sel].path[0]) ? ent[sel].path : NULL;

    form_read(dev, &boot);
    if ((err = validate(dev, &cur))) { ask("OK", err); return; }
    sprintf(path, "%s/%s", boot ? DIR_BOOT : DIR_STORAGE, dev);
    sprintf(info, "%s.info", path);
    if ((!old || !ieq(old, path)) && exists(path)) {
        sprintf(msg, "%s already exists.\nReplace it?", path);
        if (!ask("Replace|Cancel", msg)) return;
    }
    if (!boot && !make_dir("SYS:Storage")) { ask("OK", "Cannot create SYS:Storage."); return; }
    if (!make_dir(boot ? DIR_BOOT : DIR_STORAGE)) {
        sprintf(msg, "Cannot create %s.", boot ? DIR_BOOT : DIR_STORAGE);
        ask("OK", msg);
        return;
    }
    if ((err = write_mountlist(path, &cur))) { ask("OK", err); return; }

    /* renamed or moved: the icon follows, the old file goes */
    if (old && !ieq(old, path)) {
        sprintf(oinfo, "%s.info", old);
        if (exists(oinfo)) {
            if (!exists(info) && Rename((STRPTR)oinfo, (STRPTR)info)) moved = TRUE;
            else DeleteFile((STRPTR)oinfo);
        }
        DeleteFile((STRPTR)old);
    }
    if (!moved && !exists(info)) new_icon(path);
    list_refresh(dev);
    if (sel >= 0) form_load(ent[sel].dev, &ent[sel].cfg, ent[sel].boot);
}

static void do_delete(void)
{
    static char msg[300], info[170];
    Entry *e;
    if (sel < 0 || !ent[sel].path[0]) return;
    e = &ent[sel];
    sprintf(msg, "Delete %s and its icon?%s", e->path,
            e->mounted ? "\n\nThe device stays mounted until you unmount it." : "");
    if (!ask("Delete|Cancel", msg)) return;
    sprintf(info, "%s.info", e->path);
    if (!DeleteFile((STRPTR)e->path)) { ask("OK", "Cannot delete the mountlist."); return; }
    DeleteFile((STRPTR)info);
    list_refresh(NULL);
}

static void do_new(void)
{
    Config c;
    char dev[32];
    default_config(&c);
    free_dev(dev);
    sel = -1;
    GT_SetGadgetAttrs(gad[G_LIST], win, NULL, GTLV_Selected, ~0UL, TAG_END);
    form_load(dev, &c, FALSE);
    ActivateGadget(gad[G_SERVER], win, NULL);
}

/* --------------------------------------------------------- advanced win -- */

enum {
    A_UID, A_GID, A_TIMEOUT, A_RSIZE, A_WSIZE, A_PAR, A_NOTIFY, A_UMASK,
    A_SYNC, A_CASE, A_CHARSET, A_STACK, A_PRI, A_LOG, A_EXTRA, A_OK, A_CANCEL, A_MAX
};

static void do_advanced(void)
{
    static const char *slab[] = { "UID", "GID", "Timeout (s)", "RSIZE", "WSIZE", "PAR",
                                  "Notify poll (s)", "UMASK" };
    char *sval[8];
    struct Gadget *ag[A_MAX], *alist = NULL, *g;
    struct NewGadget ng;
    struct Window *aw;
    Config c = cur;
    int i, sync = c.sync, case_ = c.case_, charset = c.charset;
    UWORD left = scr->WBorLeft + 8, top = scr->WBorTop + fh + 1 + 6;
    UWORD rh = fh + 6, lw = 16 * cw, fw = 10 * cw;
    UWORD x2 = left + lw + fw + 3 * cw, lw2 = 12 * cw, fw2 = 24 * cw;
    UWORD width = x2 + lw2 + fw2 + 8 + scr->WBorRight;
    BOOL done = FALSE, ok = FALSE;

    sval[0] = c.uid; sval[1] = c.gid; sval[2] = c.timeout; sval[3] = c.rsize;
    sval[4] = c.wsize; sval[5] = c.par; sval[6] = c.notifypoll; sval[7] = c.umask;

    memset(ag, 0, sizeof(ag));
    if (!(g = CreateContext(&alist))) return;
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = tattr;
    ng.ng_VisualInfo = vi;

    /* left column: numbers */
    for (i = 0; i < 8; i++) {
        ng.ng_LeftEdge = left + lw; ng.ng_TopEdge = top + i * rh;
        ng.ng_Width = fw; ng.ng_Height = rh - 2;
        ng.ng_GadgetText = (UBYTE *)slab[i]; ng.ng_GadgetID = A_UID + i;
        ng.ng_Flags = PLACETEXT_LEFT;
        g = ag[A_UID + i] = CreateGadget(STRING_KIND, g, &ng,
                GTST_String, (IPTR)sval[i], GTST_MaxChars, SLEN - 1, TAG_END);
    }
    /* right column */
    ng.ng_LeftEdge = x2 + lw2; ng.ng_Width = fw2;
    ng.ng_TopEdge = top; ng.ng_GadgetText = (UBYTE *)"SYNC"; ng.ng_GadgetID = A_SYNC;
    g = ag[A_SYNC] = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (IPTR)sync_lab,
                                  GTCY_Active, sync, TAG_END);
    ng.ng_TopEdge = top + rh; ng.ng_GadgetText = (UBYTE *)"CASE"; ng.ng_GadgetID = A_CASE;
    g = ag[A_CASE] = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (IPTR)case_lab,
                                  GTCY_Active, case_, TAG_END);
    ng.ng_TopEdge = top + 2 * rh; ng.ng_GadgetText = (UBYTE *)"CHARSET"; ng.ng_GadgetID = A_CHARSET;
    g = ag[A_CHARSET] = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (IPTR)charset_lab,
                                     GTCY_Active, charset, TAG_END);
    ng.ng_TopEdge = top + 3 * rh; ng.ng_GadgetText = (UBYTE *)"Stack size"; ng.ng_GadgetID = A_STACK;
    g = ag[A_STACK] = CreateGadget(STRING_KIND, g, &ng, GTST_String, (IPTR)c.stack,
                                   GTST_MaxChars, SLEN - 1, TAG_END);
    ng.ng_TopEdge = top + 4 * rh; ng.ng_GadgetText = (UBYTE *)"Priority"; ng.ng_GadgetID = A_PRI;
    g = ag[A_PRI] = CreateGadget(STRING_KIND, g, &ng, GTST_String, (IPTR)c.pri,
                                 GTST_MaxChars, SLEN - 1, TAG_END);
    ng.ng_TopEdge = top + 5 * rh; ng.ng_GadgetText = (UBYTE *)"Log file"; ng.ng_GadgetID = A_LOG;
    g = ag[A_LOG] = CreateGadget(STRING_KIND, g, &ng, GTST_String, (IPTR)c.log,
                                 GTST_MaxChars, sizeof(c.log) - 1, TAG_END);
    /* full width: other options */
    ng.ng_LeftEdge = left + lw; ng.ng_TopEdge = top + 8 * rh + 4;
    ng.ng_Width = width - scr->WBorRight - 8 - (left + lw);
    ng.ng_GadgetText = (UBYTE *)"Other options"; ng.ng_GadgetID = A_EXTRA;
    g = ag[A_EXTRA] = CreateGadget(STRING_KIND, g, &ng, GTST_String, (IPTR)c.extra,
                                   GTST_MaxChars, sizeof(c.extra) - 1, TAG_END);
    /* buttons */
    ng.ng_TopEdge = top + 9 * rh + 10; ng.ng_Width = 12 * cw;
    ng.ng_LeftEdge = left; ng.ng_GadgetText = (UBYTE *)"_OK"; ng.ng_GadgetID = A_OK;
    ng.ng_Flags = PLACETEXT_IN;
    g = ag[A_OK] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    ng.ng_LeftEdge = width - scr->WBorRight - 8 - 12 * cw;
    ng.ng_GadgetText = (UBYTE *)"_Cancel"; ng.ng_GadgetID = A_CANCEL;
    g = ag[A_CANCEL] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    if (!g) { FreeGadgets(alist); return; }

    aw = OpenWindowTags(NULL,
            WA_Left, win->LeftEdge + 20, WA_Top, win->TopEdge + 20,
            WA_Width, width,
            WA_Height, top + 10 * rh + 14 + scr->WBorBottom,
            WA_Title, (IPTR)"NFSPrefs: advanced options",
            WA_PubScreen, (IPTR)scr, WA_Gadgets, (IPTR)alist,
            WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
            WA_Activate, TRUE, WA_RMBTrap, TRUE,
            WA_IDCMP, STRINGIDCMP | BUTTONIDCMP | CYCLEIDCMP | IDCMP_CLOSEWINDOW |
                      IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY,
            TAG_END);
    if (!aw) { FreeGadgets(alist); return; }
    GT_RefreshWindow(aw, NULL);
    busy(TRUE);

    while (!done) {
        struct IntuiMessage *m;
        WaitPort(aw->UserPort);
        while ((m = GT_GetIMsg(aw->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            struct Gadget *mg = (struct Gadget *)m->IAddress;
            GT_ReplyIMsg(m);
            switch (cls) {
            case IDCMP_CLOSEWINDOW: done = TRUE; break;
            case IDCMP_REFRESHWINDOW: GT_BeginRefresh(aw); GT_EndRefresh(aw, TRUE); break;
            case IDCMP_VANILLAKEY:
                if (code == 'o' || code == 'O' || code == 13) { ok = TRUE; done = TRUE; }
                else if (code == 'c' || code == 'C' || code == 27) done = TRUE;
                break;
            case IDCMP_GADGETUP:
                switch (mg->GadgetID) {
                case A_SYNC:    sync = code; break;
                case A_CASE:    case_ = code; break;
                case A_CHARSET: charset = code; break;
                case A_OK:      ok = TRUE; done = TRUE; break;
                case A_CANCEL:  done = TRUE; break;
                }
                break;
            }
        }
    }
    if (ok) {
        for (i = 0; i < 8; i++)
            scopy(sval[i], trim((char *)((struct StringInfo *)ag[A_UID + i]->SpecialInfo)->Buffer),
                  SLEN);
        scopy(c.stack, trim((char *)((struct StringInfo *)ag[A_STACK]->SpecialInfo)->Buffer), SLEN);
        scopy(c.pri, trim((char *)((struct StringInfo *)ag[A_PRI]->SpecialInfo)->Buffer), SLEN);
        scopy(c.log, trim((char *)((struct StringInfo *)ag[A_LOG]->SpecialInfo)->Buffer),
              sizeof(c.log));
        scopy(c.extra, trim((char *)((struct StringInfo *)ag[A_EXTRA]->SpecialInfo)->Buffer),
              sizeof(c.extra));
        c.sync = sync; c.case_ = case_; c.charset = charset;
        /* main window fields are read again from their gadgets */
        cur = c;
    }
    CloseWindow(aw);
    FreeGadgets(alist);
    busy(FALSE);
}

/* ------------------------------------------------------------ main window -- */

static BOOL open_main(void)
{
    struct NewGadget ng;
    struct Gadget *g;
    UWORD left = scr->WBorLeft + 8, top = scr->WBorTop + fh + 1 + 6;
    UWORD rh = fh + 6, lw = 10 * cw, inner = 64 * cw;
    UWORD width = left + inner + 8 + scr->WBorRight;
    UWORD y, bw = (inner - 3 * 8) / 4;
    int i;
    static const char *blab[] = { "_New", "_Mount", "_Unmount", "_Delete" };
    static const char *flab[] = { "D_evice", "_Server", "E_xport", "V_olume" };
    static const UWORD fmax[] = { 30, 127, 255, 31 };

    if (!(g = CreateContext(&glist))) return FALSE;
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = tattr;
    ng.ng_VisualInfo = vi;

    y = top + fh + 4;
    ng.ng_LeftEdge = left; ng.ng_TopEdge = y; ng.ng_Width = inner;
    ng.ng_Height = 7 * fh + 4;
    ng.ng_GadgetText = (UBYTE *)"NFS volumes"; ng.ng_GadgetID = G_LIST;
    ng.ng_Flags = PLACETEXT_ABOVE | NG_HIGHLABEL;
    g = gad[G_LIST] = CreateGadget(LISTVIEW_KIND, g, &ng,
            GTLV_Labels, (IPTR)&entlist, GTLV_ShowSelected, 0, TAG_END);
    y += 7 * fh + 4 + 4;

    ng.ng_Flags = PLACETEXT_IN; ng.ng_Height = rh; ng.ng_TopEdge = y; ng.ng_Width = bw;
    for (i = 0; i < 4; i++) {
        ng.ng_LeftEdge = left + i * (bw + 8);
        ng.ng_GadgetText = (UBYTE *)blab[i]; ng.ng_GadgetID = G_NEW + i;
        g = gad[G_NEW + i] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    }
    y += rh + 10;

    ng.ng_Flags = PLACETEXT_LEFT; ng.ng_Height = rh - 2;
    for (i = 0; i < 4; i++) {
        ng.ng_LeftEdge = left + lw; ng.ng_TopEdge = y; ng.ng_Width = inner - lw;
        if (i == 0 || i == 3) ng.ng_Width = 20 * cw;
        ng.ng_GadgetText = (UBYTE *)flab[i]; ng.ng_GadgetID = G_DEVICE + i;
        g = gad[G_DEVICE + i] = CreateGadget(STRING_KIND, g, &ng,
                GTST_MaxChars, fmax[i], GT_Underscore, '_', TAG_END);
        y += rh;
    }
    ng.ng_LeftEdge = left + lw; ng.ng_TopEdge = y; ng.ng_Width = 26; ng.ng_Height = fh + 3;
    ng.ng_Flags = PLACETEXT_RIGHT;
    ng.ng_GadgetText = (UBYTE *)"_Read only"; ng.ng_GadgetID = G_RO;
    g = gad[G_RO] = CreateGadget(CHECKBOX_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    ng.ng_LeftEdge = left + lw + 20 * cw;
    ng.ng_GadgetText = (UBYTE *)"Mount at _boot"; ng.ng_GadgetID = G_BOOT;
    g = gad[G_BOOT] = CreateGadget(CHECKBOX_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    y += rh + 10;

    ng.ng_Flags = PLACETEXT_IN; ng.ng_Height = rh; ng.ng_TopEdge = y; ng.ng_Width = bw;
    ng.ng_LeftEdge = left;
    ng.ng_GadgetText = (UBYTE *)"S_ave"; ng.ng_GadgetID = G_SAVE;
    g = gad[G_SAVE] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    ng.ng_LeftEdge = left + bw + 8;
    ng.ng_GadgetText = (UBYTE *)"Ad_vanced..."; ng.ng_GadgetID = G_ADV;
    g = gad[G_ADV] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    ng.ng_LeftEdge = left + 3 * (bw + 8);
    ng.ng_GadgetText = (UBYTE *)"_Quit"; ng.ng_GadgetID = G_QUIT;
    g = gad[G_QUIT] = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_END);
    y += rh + 6;
    if (!g) return FALSE;

    win = OpenWindowTags(NULL,
            WA_Width, width, WA_Height, y + scr->WBorBottom,
            WA_Title, (IPTR)"NFSPrefs",
            WA_ScreenTitle, (IPTR)(verstag + 6),
            WA_PubScreen, (IPTR)scr, WA_Gadgets, (IPTR)glist,
            WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
            WA_Activate, TRUE, WA_RMBTrap, TRUE,
            WA_IDCMP, LISTVIEWIDCMP | BUTTONIDCMP | STRINGIDCMP | CHECKBOXIDCMP |
                      IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY,
            TAG_END);
    if (!win) return FALSE;
    GT_RefreshWindow(win, NULL);
    return TRUE;
}

/* keyboard shortcuts of the main window */
static int key_gadget(UWORD code)
{
    switch (lc(code)) {
    case 'n': return G_NEW;    case 'm': return G_MOUNT;
    case 'u': return G_UNMOUNT; case 'd': return G_DELETE;
    case 'a': return G_SAVE;   case 'v': return G_ADV;
    case 'q': return G_QUIT;
    case 'e': return G_DEVICE; case 's': return G_SERVER;
    case 'x': return G_EXPORT; case 'o': return G_VOLUME;
    case 'r': return G_RO;     case 'b': return G_BOOT;
    }
    return -1;
}

static void main_loop(void)
{
    BOOL quit = FALSE;
    while (!quit) {
        struct IntuiMessage *m;
        WaitPort(win->UserPort);
        while ((m = GT_GetIMsg(win->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            struct Gadget *mg = (struct Gadget *)m->IAddress;
            int id = -1;
            GT_ReplyIMsg(m);
            if (cls == IDCMP_CLOSEWINDOW) { quit = TRUE; continue; }
            if (cls == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); continue; }
            if (cls == IDCMP_GADGETUP) id = mg->GadgetID;
            if (cls == IDCMP_VANILLAKEY) {
                id = key_gadget(code);
                if (id >= G_DEVICE && id <= G_VOLUME) { ActivateGadget(gad[id], win, NULL); continue; }
                if (id == G_RO || id == G_BOOT) { cset(win, gad[id], !cget(gad[id])); continue; }
                if (id == G_DELETE && (gad[G_DELETE]->Flags & GFLG_DISABLED)) continue;
            }
            switch (id) {
            case G_LIST:
                if (code < nent) {
                    sel = code;
                    if (ent[sel].path[0])
                        form_load(ent[sel].dev, &ent[sel].cfg, ent[sel].boot);
                    else {
                        Config c;
                        default_config(&c);
                        form_load(ent[sel].dev, &c, FALSE);
                    }
                }
                break;
            case G_NEW:     do_new(); break;
            case G_MOUNT:   do_mount(); break;
            case G_UNMOUNT: do_unmount(); break;
            case G_DELETE:  do_delete(); break;
            case G_SAVE:    do_save(); break;
            case G_ADV:     do_advanced(); break;
            case G_QUIT:    quit = TRUE; break;
            }
        }
    }
}

/* ------------------------------------------------------------------ main -- */

static void startup_checks(void)
{
    struct Library *sock;
    static char msg[400];
    msg[0] = 0;
    if (!exists("L:nfs-handler"))
        cat(msg, sizeof(msg), "L:nfs-handler not found: install NG-nfs-handler first,\n"
                              "or Mount will fail.\n");
    if ((sock = OpenLibrary((STRPTR)"bsdsocket.library", 0))) CloseLibrary(sock);
    else cat(msg, sizeof(msg), "bsdsocket.library is not available: start your TCP/IP\n"
                               "stack before mounting.\n");
    if (sysid != SYS_OS4 && !exists("C:NFSDismount"))
        cat(msg, sizeof(msg), "C:NFSDismount not found: Unmount will not work.\n");
    if (msg[0]) ask("Continue", msg);
}

int main(void)
{
    struct TextFont *tf;
    int rc = 20;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (!IntuitionBase || !GfxBase || !GadToolsBase) goto out;

    sysid = detect_system();
    NewList(&entlist);

    if (!(scr = LockPubScreen(NULL))) goto out;
    if (!(vi = GetVisualInfo(scr, TAG_END))) goto out;

    /* screen font, topaz 8 if the window would not fit */
    tattr = scr->Font;
    tf = OpenFont(tattr);
    fh = tf ? tf->tf_YSize : 8;
    cw = tf ? tf->tf_XSize : 8;
    if (tf) CloseFont(tf);
    if (64 * cw + 40 > scr->Width || 22 * (fh + 6) > scr->Height) {
        tattr = &topaz8; fh = 8; cw = 8;
    }

    rescan();
    if (!open_main()) goto out;
    startup_checks();
    do_new();
    main_loop();
    rc = 0;

out:
    if (win) CloseWindow(win);
    if (glist) FreeGadgets(glist);
    if (vi) FreeVisualInfo(vi);
    if (scr) UnlockPubScreen(NULL, scr);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
