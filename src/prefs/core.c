/*
 * NFSPrefs -- the part without a user interface: mountlists (read and
 * write), the volume list, validation, commands, the default icon.
 *
 * License: LGPL-2.1
 * Copyright (C) 2026 VagaPPC (Benedetto Lorello)
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "core.h"
#include "tz.h"

extern struct ExecBase *SysBase;

/* ------------------------------------------------------------- debug log -- */

char dbgfile[256];
void dlog(const char *fmt, ...)
{
    static char line[512];
    va_list ap;
    BPTR f;
    if (!dbgfile[0]) return;
    va_start(ap, fmt);
    vsprintf(line, fmt, ap);
    va_end(ap);
    if (!(f = Open((STRPTR)dbgfile, MODE_READWRITE))) return;
    Seek(f, 0, OFFSET_END);
    FPuts(f, (STRPTR)line);
    FPuts(f, (STRPTR)"\n");
    Close(f);
}

/* ---------------------------------------------------------------- system -- */

int sysid;
const char *sysname[] = { "AmigaOS 3.x", "AmigaOS 4.1", "MorphOS", "AROS 68k" };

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

BOOL exists(const char *path)
{
    APTR old = req_off();
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    req_on(old);
    if (!l) return FALSE;
    UnLock(l);
    return TRUE;
}

/* same detection as the Installer script */
int detect_system(void)
{
    struct Library *aros = OpenLibrary((STRPTR)"aros.library", 0);
    if (aros) { CloseLibrary(aros); return SYS_AROS; }
    if (SysBase->LibNode.lib_Version >= 50)
        return exists("MOSSYS:") ? SYS_MOS : SYS_OS4;
    return SYS_OS3;
}

/* --------------------------------------------------------------- strings -- */

static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

BOOL ieq(const char *a, const char *b)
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

void scopy(char *d, const char *s, size_t n)
{
    if (!n) return;
    while (--n && *s) *d++ = *s++;
    *d = 0;
}

char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

void cat(char *d, size_t n, const char *s)
{
    size_t l = strlen(d);
    if (l < n) scopy(d + l, s, n - l);
}

/* ---------------------------------------------------------------- config -- */

const char *sync_lab[]    = { "Default (NO)", "YES", "NO", NULL };
const char *case_lab[]    = { "Default (INSENSITIVE)", "INSENSITIVE", "SENSITIVE", NULL };
const char *charset_lab[] = { "Default (LATIN1)", "LATIN1", "RAW", NULL };

const char *tz_lab[] = {
    "System", "Custom",
    "UTC",
    "UK, Ireland, Portugal (GMT/BST)",
    "Central Europe (CET/CEST)",
    "Eastern Europe (EET/EEST)",
    "Moscow (MSK)",
    "India (IST)",
    "China (CST)",
    "Japan (JST)",
    "Sydney, Melbourne (AEST/AEDT)",
    "New Zealand (NZST/NZDT)",
    "Brazil, Sao Paulo (-03)",
    "US Eastern (EST/EDT)",
    "US Central (CST/CDT)",
    "US Mountain (MST/MDT)",
    "US Pacific (PST/PDT)",
    NULL
};
const char *tz_val[] = {
    "", "",
    "UTC0",
    "GMT0BST,M3.5.0/1,M10.5.0",
    "CET-1CEST,M3.5.0,M10.5.0/3",
    "EET-2EEST,M3.5.0/3,M10.5.0/4",
    "MSK-3",
    "IST-5:30",
    "CST-8",
    "JST-9",
    "AEST-10AEDT,M10.1.0,M4.1.0/3",
    "NZST-12NZDT,M9.5.0,M4.1.0/3",
    "<-03>3",
    "EST5EDT,M3.2.0,M11.1.0",
    "CST6CDT,M3.2.0,M11.1.0",
    "MST7MDT,M3.2.0,M11.1.0",
    "PST8PDT,M3.2.0,M11.1.0",
    NULL
};

int tz_index(const char *tz)
{
    int i;
    if (!tz[0]) return 0;
    for (i = 2; tz_lab[i]; i++) if (ieq(tz, tz_val[i])) return i;
    return 1;
}

static int pick(const char *v, const char **lab)
{
    int i;
    for (i = 1; lab[i]; i++) if (ieq(v, lab[i])) return i;
    return -1;
}

Entry ent[MAXENT];
int   nent;

static const char *default_stack(void);

/* empty fields get the values the handler uses anyway (nfs-handler.c),
 * so the Advanced page shows them; nothing changes for the handler */
void fill_defaults(Config *c)
{
    if (!c->timeout[0])    strcpy(c->timeout, "10");
    if (!c->rsize[0])      strcpy(c->rsize, "16384");
    if (!c->wsize[0])      strcpy(c->wsize, "16384");
    if (!c->par[0])        strcpy(c->par, "4");
    if (!c->notifypoll[0]) strcpy(c->notifypoll, "4");
    if (!c->umask[0])      strcpy(c->umask, "022");
    if (!c->stack[0])      strcpy(c->stack, default_stack());
    if (!c->pri[0])        strcpy(c->pri, "5");
}

/* a new volume: the defaults, and UID and GID 1000 (the first user on
 * most Linux systems); without them the handler would be nobody (65534) */
void default_config(Config *c)
{
    memset(c, 0, sizeof(*c));
    strcpy(c->uid, "1000");
    strcpy(c->gid, "1000");
    fill_defaults(c);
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
                "PAR", "NOTIFYPOLL", "TZ", "UAEMETA", "HARD", "UAEFSDB", NULL };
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
        else if (ieq(k, "TZ"))         scopy(c->tz, v, sizeof(c->tz));
        else if (ieq(k, "UAEMETA"))    c->nometa = ieq(v, "NO") || ieq(v, "OFF");
        else if (ieq(k, "UAEFSDB"))    c->fsdb = ieq(v, "YES") || ieq(v, "ON");
        else if (ieq(k, "HARD"))       c->hard = ieq(v, "YES") || ieq(v, "ON");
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
    /* NFS if nfs-handler appears anywhere outside the comments: Handler,
     * FileSystem, a path of one's own... */
    nfs = icontains(buf, "nfs-handler");

    for (line = buf; line && *line; line = next) {
        char *k, *v, *eq;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        k = trim(line);
        v = trim(eq + 1);
        if (ieq(k, "StackSize")) {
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
    add_opt(d, n, "TZ", c->tz);
    if (c->nometa)  add_opt(d, n, "UAEMETA", "NO");
    if (c->fsdb)    add_opt(d, n, "UAEFSDB", "YES");
    if (c->hard)    add_opt(d, n, "HARD", "YES");
    add_opt(d, n, "LOG", c->log);
    if (c->ro) { if (d[0]) cat(d, n, " "); cat(d, n, "READONLY"); }
    if (c->extra[0]) { if (d[0]) cat(d, n, " "); cat(d, n, c->extra); }
}

static const char *default_stack(void)
{
    return (sysid == SYS_OS4 || sysid == SYS_MOS) ? "65536" : "32768";
}

/* write the mountlist; returns NULL or an error message */
const char *write_mountlist(const char *path, const Config *c)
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

BOOL dev_mounted(const char *dev)
{
    struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
    BOOL found = FindDosEntry(dl, (STRPTR)dev, LDF_DEVICES) != NULL;
    UnLockDosList(LDF_DEVICES | LDF_READ);
    return found;
}

Entry *find_dev(const char *dev)
{
    int i;
    for (i = 0; i < nent; i++) if (ieq(ent[i].dev, dev)) return &ent[i];
    return NULL;
}

/* the mountlists of one directory (lock), listed with the logical path
 * dir/name; a name already found is skipped (multi-assign: DOS too takes
 * the first one) */
static void scan_lock(BPTR l, const char *dir, BOOL boot)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    static char buf[4096];

    if (!Examine(l, &fib) || fib.fib_DirEntryType <= 0) {
        dlog("  not a directory");
        return;
    }
    while (nent < MAXENT && ExNext(l, &fib)) {
        Entry *e = &ent[nent];
        BPTR fh, old;
        LONG n;
        size_t nl = strlen(fib.fib_FileName);
        dlog("  %s type %ld size %ld", fib.fib_FileName, (long)fib.fib_DirEntryType,
             (long)fib.fib_Size);
        if (fib.fib_DirEntryType > 0) continue;
        if (nl > 5 && ieq(fib.fib_FileName + nl - 5, ".info")) continue;
        if (fib.fib_Size <= 0 || fib.fib_Size >= (LONG)sizeof(buf)) {
            dlog("    skipped: size");
            continue;
        }
        if (nl >= sizeof(e->dev)) { dlog("    skipped: name too long"); continue; }
        {
            int i;
            for (i = 0; i < nent && !(ent[i].boot == boot && ieq(ent[i].dev, fib.fib_FileName)); i++) ;
            if (i < nent) { dlog("    skipped: already found in another directory"); continue; }
        }
        memset(e, 0, sizeof(*e));
        sprintf(e->path, "%s/%s", dir, fib.fib_FileName);
        /* opened in this very directory, not through the assign */
        old = CurrentDir(l);
        fh = Open((STRPTR)fib.fib_FileName, MODE_OLDFILE);
        CurrentDir(old);
        if (!fh) { dlog("    cannot open it"); continue; }
        n = Read(fh, buf, sizeof(buf) - 1);
        Close(fh);
        if (n <= 0) { dlog("    cannot read it"); continue; }
        buf[n] = 0;
        if (!parse_mountlist(buf, &e->cfg)) { dlog("    not nfs-handler"); continue; }
        fill_defaults(&e->cfg);
        dlog("    NFS: %s:%s", e->cfg.server, e->cfg.export_);
        scopy(e->dev, fib.fib_FileName, sizeof(e->dev));
        e->boot = boot;
        nent++;
    }
}

/* every directory of dir: DEVS: can be a multi-assign (MorphOS:
 * MOSSYS:Devs and SYS:Devs) */
static void scan_dir(const char *dir, BOOL boot)
{
    struct DevProc *dvp = NULL;
    const char *rel = strchr(dir, ':') + 1;
    APTR oldwin = req_off();

    while ((dvp = GetDeviceProc((STRPTR)dir, dvp))) {
        BPTR old, l;
        if (!dvp->dvp_Lock) {
            /* root of a volume: the plain path */
            l = Lock((STRPTR)dir, ACCESS_READ);
        } else {
            old = CurrentDir(dvp->dvp_Lock);
            l = Lock((STRPTR)rel, ACCESS_READ);
            CurrentDir(old);
        }
        dlog("scan %s (%s): lock %s", dir,
             (dvp->dvp_Flags & DVPF_ASSIGN) ? "assign" : "volume", l ? "ok" : "FAILED");
        if (l) {
            scan_lock(l, dir, boot);
            UnLock(l);
        }
        if (!(dvp->dvp_Flags & DVPF_ASSIGN)) break;
    }
    if (dvp) FreeDeviceProc(dvp);
    req_on(oldwin);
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
        bstr_copy(dl->dol_Name, name, sizeof(name));
        dlog("device %s: handler %s", name, handler);
        if (!icontains(handler, "nfs-handler")) continue;
        if (!name[0] || find_dev(name)) continue;
        memset(&ent[nent], 0, sizeof(Entry));
        scopy(ent[nent].dev, name, sizeof(ent[nent].dev));
        nent++;
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);
}

void free_dev(char *d)
{
    int i;
    for (i = 0; i < 100; i++) {
        sprintf(d, "NFS%d", i);
        if (!find_dev(d) && !dev_mounted(d)) return;
    }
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

const char *validate(const char *dev, const Config *c)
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
    if (c->tz[0] && (!plain(c->tz) || !tz_set(c->tz)))
        return "The time zone is not a valid POSIX TZ string\n"
               "(for example CET-1CEST,M3.5.0,M10.5.0/3).";
    make_startup(c, st, sizeof(st));
    if (strlen(st) > 500) {
        sprintf(msg, "The options are too long (%ld characters, at most 500).",
                (long)strlen(st));
        return msg;
    }
    return NULL;
}

/* ------------------------------------------------------------- commands -- */

char cmdout[512];

/* runs a command, output in cmdout; returns its return code (-1 = not run) */
LONG run_cmd(const char *cmd)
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

BOOL make_dir(const char *path)
{
    BPTR l;
    if (exists(path)) return TRUE;
    if (!(l = CreateDir((STRPTR)path))) return FALSE;
    UnLock(l);
    return TRUE;
}

/* default icon of the mountlists: src/prefs/mountlist.info, built in
 * (mountlist_icon.h is generated by the Makefile) */
#include "mountlist_icon.h"     /* generated by the Makefile */

void new_icon(const char *path)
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

/* every NFS volume: mountlists in DEVS and Storage, then the devices
 * mounted without a file */
void scan_all(void)
{
    int i;
    nent = 0;
    scan_dir(DIR_BOOT, TRUE);
    scan_dir(DIR_STORAGE, FALSE);
    scan_doslist();
    for (i = 0; i < nent; i++) ent[i].mounted = dev_mounted(ent[i].dev);
}
