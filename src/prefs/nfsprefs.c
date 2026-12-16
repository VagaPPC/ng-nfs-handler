/*
 * NFSPrefs -- create, mount and unmount NG-nfs-handler volumes
 *
 * One 68k binary (68020+) for AmigaOS 3.x, AmigaOS 4.1 (emulation),
 * MorphOS (Trance) and AROS 68k. MUI interface (MUI 3.8 or newer, Zune
 * on AROS); the part without an interface is in core.c.
 *
 *   - lists the NFS mountlists in DEVS:DOSDrivers and SYS:Storage/DOSDrivers
 *     (Handler = L:nfs-handler) and the NFS devices mounted without a file
 *   - edits them in a form with two pages, "Volume" and "Advanced"
 *   - the Server field has a pop-up list with the NFS servers found on the
 *     network (broadcast to the portmapper), the Export field one with
 *     the exports of the server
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

/* the MUIC_ class names are plain strings, the prototypes want UBYTE */
#pragma GCC diagnostic ignored "-Wpointer-sign"

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <clib/alib_protos.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <libraries/gadtools.h>
#include <graphics/view.h>
/* MUI_NewObject() and MUI_MakeObject() as real functions (mui_stubs.c):
 * the inline macros cannot be nested inside the Object ... End macros */
#define NO_INLINE_VARARGS
#include <libraries/mui.h>
#include <proto/muimaster_lib.h>
#undef NO_INLINE_VARARGS
#undef MUI_NewObject
#undef MUI_MakeObject
#undef MUI_Request
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "core.h"
#include "exports.h"
#include "about_art.h"
#include "version.h"          /* PKG_VERSION, da src/dos (-Isrc/dos) */

#ifndef IPTR
#define IPTR ULONG
#endif
#ifndef MAKE_ID
#define MAKE_ID(a,b,c,d) ((ULONG)(a)<<24 | (ULONG)(b)<<16 | (ULONG)(c)<<8 | (ULONG)(d))
#endif

/* BUILD_NUM e BUILD_DATE dal Makefile (.buildnum-nfsprefs) */
#ifndef BUILD_NUM
#define BUILD_NUM 0
#endif
#ifndef BUILD_DATE
#define BUILD_DATE "02.12.2026"
#endif
#define VSTR2(x) #x
#define VSTR(x)  VSTR2(x)
static const char verstag[] __attribute__((used)) =
    "$VER: NFSPrefs 0.6 build " VSTR(BUILD_NUM) " (" BUILD_DATE ")";

extern struct ExecBase *SysBase;

struct IntuitionBase *IntuitionBase;
struct Library       *MUIMasterBase;

/* ------------------------------------------------------------- objects -- */

static Object *app, *win, *lst;
static Object *b_new, *b_mount, *b_unmount, *b_delete, *b_save, *b_quit;
static Object *s_dev, *s_server, *s_export, *s_volume, *c_ro, *c_boot;
static Object *pop_export, *exp_list, *pop_server, *srv_list, *srv_lv;
enum { N_UID, N_GID, N_TIMEOUT, N_RSIZE, N_WSIZE, N_PAR, N_NOTIFY, N_UMASK,
       N_STACK, N_PRI, N_MAX };
static Object *s_num[N_MAX], *s_log, *s_extra, *cy_sync, *cy_case, *cy_charset;
static Object *cy_tz, *s_tz, *c_meta, *c_fsdb, *c_hard;

enum { ID_LIST = 1, ID_NEW, ID_MOUNT, ID_UNMOUNT, ID_DELETE, ID_SAVE, ID_TZCY, ID_TZSTR,
       ID_ABOUT, ID_ABOUT_MUI, ID_MUI_SETTINGS, ID_ABOUT_CLOSE, ID_THANKS, ID_THANKS_CLOSE };

static int sel = -1;               /* selected entry, -1 = new */

/* list rows: a header line per group, then its entries */
static const char *hdr_name[3] = {
    "\33b--- DEVS:DOSDrivers (mounted at boot) ---",
    "\33b--- SYS:Storage/DOSDrivers ---",
    "\33b--- Mounted, no file ---"
};
static int row2ent[MAXENT + 3], nrows;

static int ent_group(const Entry *e)
{
    return !e->path[0] ? 2 : e->boot ? 0 : 1;
}

static int ent_row(int idx)
{
    int r;
    for (r = 0; r < nrows; r++) if (row2ent[r] == idx) return r;
    return -1;
}

/* ------------------------------------------------------------- helpers -- */

static LONG ask(const char *gadgets, const char *text)
{
    APTR args[1];
    args[0] = (APTR)text;
    return MUI_RequestA(app, win, 0, (STRPTR)"NFSPrefs", (STRPTR)gadgets,
                        (STRPTR)"%s", args);
}

static void busy(BOOL on)
{
    set(app, MUIA_Application_Sleep, on);
}

static const char *sget(Object *o)
{
    char *s = NULL;
    get(o, MUIA_String_Contents, &s);
    return s ? s : "";
}

static const char *trim_const(const char *s)
{
    while (*s == ' ') s++;
    return s;
}

static void sset(Object *o, const char *s)
{
    set(o, MUIA_String_Contents, (IPTR)s);
}

static Object *mkstring(int maxlen, const char *accept, int key)
{
    return StringObject, StringFrame,
        MUIA_String_MaxLen, maxlen,
        accept ? MUIA_String_Accept : TAG_IGNORE, (IPTR)accept,
        key ? MUIA_ControlChar : TAG_IGNORE, key,
        MUIA_CycleChain, TRUE,
        End;
}

static Object *mkbutton(const char *label)
{
    Object *o = MUI_MakeObject(MUIO_Button, (IPTR)label);
    if (o) set(o, MUIA_CycleChain, TRUE);
    return o;
}

static Object *mkcycle(const char **labels)
{
    return CycleObject,
        MUIA_Font, MUIV_Font_Button,
        MUIA_Cycle_Entries, (IPTR)labels,
        MUIA_CycleChain, TRUE,
        End;
}

/* ---------------------------------------------------------------- form -- */

static Object **num_obj(Config *c, int i, char **val)
{
    char *v[N_MAX];
    v[N_UID] = c->uid; v[N_GID] = c->gid; v[N_TIMEOUT] = c->timeout;
    v[N_RSIZE] = c->rsize; v[N_WSIZE] = c->wsize; v[N_PAR] = c->par;
    v[N_NOTIFY] = c->notifypoll; v[N_UMASK] = c->umask;
    v[N_STACK] = c->stack; v[N_PRI] = c->pri;
    *val = v[i];
    return &s_num[i];
}

static void set_buttons(void)
{
    set(b_delete, MUIA_Disabled, sel < 0 || !ent[sel].path[0]);
}

static void form_load(const char *dev, const Config *c, BOOL boot)
{
    Config tmp = *c;
    int i;
    sset(s_dev, dev);
    sset(s_server, c->server);
    sset(s_export, c->export_);
    sset(s_volume, c->volume);
    set(c_ro, MUIA_Selected, c->ro);
    set(c_boot, MUIA_Selected, boot);
    for (i = 0; i < N_MAX; i++) {
        char *v;
        Object **o = num_obj(&tmp, i, &v);
        sset(*o, v);
    }
    sset(s_log, c->log);
    sset(s_extra, c->extra);
    set(cy_sync, MUIA_Cycle_Active, c->sync);
    set(cy_case, MUIA_Cycle_Active, c->case_);
    set(cy_charset, MUIA_Cycle_Active, c->charset);
    sset(s_tz, c->tz);
    nnset(cy_tz, MUIA_Cycle_Active, tz_index(c->tz));
    set(c_meta, MUIA_Selected, !c->nometa);
    set(c_fsdb, MUIA_Selected, c->fsdb);
    set(c_fsdb, MUIA_Disabled, c->nometa);
    set(c_hard, MUIA_Selected, c->hard);
    set_buttons();
}

static void form_read(char *dev, BOOL *boot, Config *c)
{
    static char tmp[300];
    ULONG v;
    int i;

    default_config(c);
#define RD(obj, dst) do { scopy(tmp, sget(obj), sizeof(tmp)); \
                          scopy(dst, trim(tmp), sizeof(dst)); } while (0)
    RD(s_dev, tmp);
    scopy(dev, trim(tmp), 32);
    if (strchr(dev, ':')) *strchr(dev, ':') = 0;
    RD(s_server, c->server);
    RD(s_export, c->export_);
    RD(s_volume, c->volume);
    RD(s_log, c->log);
    RD(s_extra, c->extra);
    RD(s_tz, c->tz);
#undef RD
    for (i = 0; i < N_MAX; i++) {
        char *val;
        Object **o = num_obj(c, i, &val);
        scopy(tmp, sget(*o), sizeof(tmp));
        scopy(val, trim(tmp), SLEN);
    }
    v = 0; get(c_ro, MUIA_Selected, &v); c->ro = v != 0;
    v = 0; get(c_boot, MUIA_Selected, &v); *boot = v != 0;
    v = 0; get(cy_sync, MUIA_Cycle_Active, &v); c->sync = v;
    v = 0; get(cy_case, MUIA_Cycle_Active, &v); c->case_ = v;
    v = 0; get(cy_charset, MUIA_Cycle_Active, &v); c->charset = v;
    v = 1; get(c_meta, MUIA_Selected, &v); c->nometa = v == 0;
    v = 0; get(c_fsdb, MUIA_Selected, &v); c->fsdb = v != 0;
    v = 0; get(c_hard, MUIA_Selected, &v); c->hard = v != 0;
}

/* time zone menu: a zone writes its POSIX string, System empties the
 * field, Custom leaves it for the user */
static void do_tz_cycle(void)
{
    ULONG v = 0;
    get(cy_tz, MUIA_Cycle_Active, &v);
    if (v != 1) sset(s_tz, tz_val[v]);
    if (v == 1) set(win, MUIA_Window_ActiveObject, (IPTR)s_tz);
}

/* string typed by hand: the menu follows it */
static void do_tz_string(void)
{
    static char tmp[64];
    scopy(tmp, sget(s_tz), sizeof(tmp));
    nnset(cy_tz, MUIA_Cycle_Active, tz_index(trim(tmp)));
}

static void list_refresh(const char *keep_dev)
{
    int i, grp;

    set(lst, MUIA_List_Quiet, TRUE);
    DoMethod(lst, MUIM_List_Clear);
    scan_all();
    nrows = 0;
    for (grp = 0; grp < 3; grp++) {
        BOOL first = TRUE;
        for (i = 0; i < nent; i++) {
            Entry *e = &ent[i];
            if (ent_group(e) != grp) continue;
            if (first) {
                DoMethod(lst, MUIM_List_InsertSingle, (IPTR)hdr_name[grp],
                         MUIV_List_Insert_Bottom);
                row2ent[nrows++] = -1;
                first = FALSE;
            }
            if (e->path[0])
                sprintf(e->label, "%c %-6s %.60s:%.70s", e->mounted ? '*' : ' ', e->dev,
                        e->cfg.server[0] ? e->cfg.server : "?", e->cfg.export_);
            else
                sprintf(e->label, "* %s", e->dev);
            DoMethod(lst, MUIM_List_InsertSingle, (IPTR)e->label, MUIV_List_Insert_Bottom);
            row2ent[nrows++] = i;
        }
    }
    sel = -1;
    if (keep_dev)
        for (i = 0; i < nent; i++) if (ieq(ent[i].dev, keep_dev)) { sel = i; break; }
    nnset(lst, MUIA_List_Active, sel < 0 ? MUIV_List_Active_Off : ent_row(sel));
    set(lst, MUIA_List_Quiet, FALSE);
    set_buttons();
}

/* --------------------------------------------------------- export popup -- */

/* before the list opens: ask the server; FALSE keeps it closed */
static ULONG exp_open_func(struct Hook *h, Object *list, Object *str)
{
    static char buf[4096], server[128];
    const char *err, *p, *cur;
    int n, row = 0;
    (void)h; (void)list;

    scopy(server, sget(s_server), sizeof(server));
    scopy(server, trim(server), sizeof(server));
    if (!server[0]) { ask("*OK", "Enter the NFS server first."); return FALSE; }
    busy(TRUE);
    n = prefs_get_exports(server, 5000, buf, sizeof(buf), &err);
    busy(FALSE);
    dlog("exports of %s: %ld%s%s", server, (long)n, err ? ", " : "", err ? err : "");
    if (n < 0) { ask("*OK", err); return FALSE; }
    if (n == 0) { ask("*OK", "The server has no exports."); return FALSE; }

    cur = sget(str);
    set(exp_list, MUIA_List_Quiet, TRUE);
    DoMethod(exp_list, MUIM_List_Clear);
    for (p = buf, n = 0; *p; p += strlen(p) + 1, n++) {
        DoMethod(exp_list, MUIM_List_InsertSingle, (IPTR)p, MUIV_List_Insert_Bottom);
        if (!strcmp(p, cur)) row = n;
    }
    set(exp_list, MUIA_List_Active, row);
    set(exp_list, MUIA_List_Quiet, FALSE);
    return TRUE;
}

/* the list closed with a choice: copy it to the field */
static ULONG exp_close_func(struct Hook *h, Object *list, Object *str)
{
    char *p = NULL;
    (void)h; (void)list;
    DoMethod(exp_list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, (IPTR)&p);
    if (p) sset(str, p);
    return 0;
}

static struct Hook exp_open_hook, exp_close_hook;

/* ------------------------------------------------------- server popup -- */

#define SEARCH_MS 5000

/* before the list opens: look for servers on the network */
static ULONG srv_open_func(struct Hook *h, Object *list, Object *str)
{
    static char buf[4096];
    const char *err, *p, *cur;
    int n, row = 0;
    (void)h; (void)list;

    busy(TRUE);
    n = prefs_find_servers(SEARCH_MS, buf, sizeof(buf), &err);
    busy(FALSE);
    dlog("servers found: %ld%s%s", (long)n, err ? ", " : "", err ? err : "");
    if (n < 0) { ask("*OK", err); return FALSE; }
    if (n == 0) {
        ask("*OK", "No NFS server answered on the local network.\n\n"
                   "Check that the server is on and that rpcbind and mountd\n"
                   "are running, or enter its name or address by hand.");
        return FALSE;
    }
    cur = sget(str);
    set(srv_list, MUIA_List_Quiet, TRUE);
    DoMethod(srv_list, MUIM_List_Clear);
    for (p = buf, n = 0; *p; p += strlen(p) + 1, n++) {
        const char *name = strchr(p, ' ');
        DoMethod(srv_list, MUIM_List_InsertSingle, (IPTR)p, MUIV_List_Insert_Bottom);
        /* the current server, by address or by name */
        if (cur[0] && (!strncmp(p, cur, strlen(cur)) ||
                       (name && ieq(trim_const(name), cur))))
            row = n;
    }
    set(srv_list, MUIA_List_Active, row);
    set(srv_list, MUIA_List_Quiet, FALSE);
    return TRUE;
}

/* the list closed with a choice: the name if there is one, else the IP */
static ULONG srv_close_func(struct Hook *h, Object *list, Object *str)
{
    static char ip[160];
    char *p = NULL, *name;
    (void)h; (void)list;
    DoMethod(srv_list, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, (IPTR)&p);
    if (!p) return 0;
    scopy(ip, p, sizeof(ip));
    if ((name = strchr(ip, ' '))) {
        *name++ = 0;
        while (*name == ' ') name++;
    }
    sset(str, name && *name ? name : ip);
    return 0;
}

static struct Hook srv_open_hook, srv_close_hook;

/* ------------------------------------------------------------- commands -- */

static void report(const char *what, LONG rc)
{
    static char msg[700];
    if (rc == -1)
        sprintf(msg, "%s: could not run the command.", what);
    else
        sprintf(msg, "%s failed (return code %ld).\n\n%s", what, (long)rc,
                cmdout[0] ? cmdout : "");
    ask("*OK", msg);
}

static void do_mount(void)
{
    static char path[64], cmd[128];
    static Config c;
    const char *err;
    char dev[32];
    BOOL boot;
    LONG rc;

    form_read(dev, &boot, &c);
    if ((err = validate(dev, &c))) { ask("*OK", err); return; }
    if (dev_mounted(dev)) { ask("*OK", "This device is already mounted."); return; }
    make_dir(TMP_DIR);
    sprintf(path, TMP_DIR "/%s", dev);
    if ((err = write_mountlist(path, &c))) { ask("*OK", err); return; }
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
    static Config c;
    char dev[32];
    BOOL boot;
    LONG rc;

    form_read(dev, &boot, &c);
    if (!dev[0] || !dev_mounted(dev)) { ask("*OK", "This device is not mounted."); return; }
    if (sysid == SYS_OS4) sprintf(cmd, "C:Dismount %s:", dev);
    else                  sprintf(cmd, "NFSDismount %s:", dev);
    busy(TRUE);
    rc = run_cmd(cmd);
    list_refresh(dev);
    busy(FALSE);
    if (rc != 0) report(sysid == SYS_OS4 ? "Dismount" : "NFSDismount", rc);
}

static void do_save(void)
{
    static char path[160], info[170], oinfo[170], msg[300];
    static Config c;
    const char *err;
    char dev[32];
    BOOL boot, moved = FALSE;
    const char *old = (sel >= 0 && ent[sel].path[0]) ? ent[sel].path : NULL;

    form_read(dev, &boot, &c);
    if ((err = validate(dev, &c))) { ask("*OK", err); return; }
    sprintf(path, "%s/%s", boot ? DIR_BOOT : DIR_STORAGE, dev);
    sprintf(info, "%s.info", path);
    if ((!old || !ieq(old, path)) && exists(path)) {
        sprintf(msg, "%s already exists.\nReplace it?", path);
        if (!ask("*Replace|Cancel", msg)) return;
    }
    if (!boot && !make_dir("SYS:Storage")) { ask("*OK", "Cannot create SYS:Storage."); return; }
    if (!make_dir(boot ? DIR_BOOT : DIR_STORAGE)) {
        sprintf(msg, "Cannot create %s.", boot ? DIR_BOOT : DIR_STORAGE);
        ask("*OK", msg);
        return;
    }
    if ((err = write_mountlist(path, &c))) { ask("*OK", err); return; }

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
    if (!ask("*Delete|Cancel", msg)) return;
    sprintf(info, "%s.info", e->path);
    if (!DeleteFile((STRPTR)e->path)) { ask("*OK", "Cannot delete the mountlist."); return; }
    DeleteFile((STRPTR)info);
    list_refresh(NULL);
}

static void do_new(void)
{
    static Config c;
    char dev[32];
    default_config(&c);
    free_dev(dev);
    sel = -1;
    nnset(lst, MUIA_List_Active, MUIV_List_Active_Off);
    form_load(dev, &c, FALSE);
    set(win, MUIA_Window_ActiveObject, (IPTR)s_server);
}

static void do_list(void)
{
    LONG row = MUIV_List_Active_Off;
    get(lst, MUIA_List_Active, &row);
    if (row < 0 || row >= nrows) return;
    if (row2ent[row] < 0) {
        /* a header line: keep the previous selection */
        nnset(lst, MUIA_List_Active, sel < 0 ? MUIV_List_Active_Off : ent_row(sel));
        return;
    }
    if (row2ent[row] == sel) return;
    sel = row2ent[row];
    if (ent[sel].path[0])
        form_load(ent[sel].dev, &ent[sel].cfg, ent[sel].boot);
    else {
        static Config c;
        default_config(&c);
        form_load(ent[sel].dev, &c, FALSE);
    }
}

/* ------------------------------------------------------------- window -- */

static Object *label(const char *text, int key)
{
    return KeyLabel2(text, key);
}

static int step = 5;

/* ---------------------------------------------------------- about -- */

/* Project and Settings menus, the usual ones of a MUI program */
static struct NewMenu menu_nm[] = {
    { NM_TITLE, (STRPTR)"Project",      NULL, 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"About...",     (STRPTR)"?", 0, 0, (APTR)ID_ABOUT },
    { NM_ITEM,  (STRPTR)"About MUI...", NULL, 0, 0, (APTR)ID_ABOUT_MUI },
    { NM_ITEM,  NM_BARLABEL,            NULL, 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Quit",         (STRPTR)"Q", 0, 0,
                (APTR)MUIV_Application_ReturnID_Quit },
    { NM_TITLE, (STRPTR)"Settings",     NULL, 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"MUI...",       NULL, 0, 0, (APTR)ID_MUI_SETTINGS },
    { NM_END,   NULL,                   NULL, 0, 0, NULL }
};

static Object *w_about, *w_thanks;

static const struct { const char *nick, *why; } thanks[4] = {
    { "kaffeine",  "for taking care of the AROS side and for the\n"
                   "indispensable bug fixes" },
    { "SkIzZoLfs", "testing and support, friendship and the\n"
                   "encouragement not to give up" },
    { "AlfredOne", "testing and invaluable suggestions" },
    { "aCube",     "for the tireless passion for Amiga" },
};

/* depth of the screen of the main window (0 = unknown) */
static int screen_depth(void)
{
    struct Screen *scr = NULL;
    struct DrawInfo *dri;
    int d = 0;
    get(win, MUIA_Window_Screen, &scr);
    if (scr && (dri = GetScreenDrawInfo(scr))) {
        d = dri->dri_Depth;
        FreeScreenDrawInfo(scr, dri);
    }
    return d;
}

static Object *ctext(const char *s)
{
    return TextObject, MUIA_Text_PreParse, (IPTR)"\33c",
                       MUIA_Text_Contents, (IPTR)s, End;
}

/* an image of the program, centered; MUI (Bodychunk, already in MUI 3.8)
 * maps its colours to the pens of the screen */
static Object *picture(const UBYTE *body, const ULONG *cols, LONG w, LONG h,
                       LONG depth, LONG comp, LONG mask, LONG transp)
{
    Object *o = BodychunkObject,
        MUIA_FixWidth, w,
        MUIA_FixHeight, h,
        MUIA_Bitmap_Width, w,
        MUIA_Bitmap_Height, h,
        MUIA_Bodychunk_Depth, depth,
        MUIA_Bodychunk_Body, (IPTR)body,
        MUIA_Bodychunk_Compression, comp,
        MUIA_Bodychunk_Masking, mask,
        MUIA_Bitmap_SourceColors, (IPTR)cols,
        transp >= 0 ? MUIA_Bitmap_Transparent : TAG_IGNORE, transp,
        MUIA_Bitmap_UseFriend, TRUE,
        MUIA_Bitmap_Precision, PRECISION_IMAGE,
        End;
    if (!o) return NULL;
    return HGroup, Child, HSpace(0), Child, o, Child, HSpace(0), End;
}

static Object *ok_row(Object **b)
{
    *b = mkbutton("_OK");
    return HGroup, Child, HSpace(0), Child, *b, Child, HSpace(0), End;
}

static void close_window(Object **w)
{
    if (!*w) return;
    set(*w, MUIA_Window_Open, FALSE);
    DoMethod(app, OM_REMMEMBER, (IPTR)*w);
    MUI_DisposeObject(*w);
    *w = NULL;
}

static void open_window(Object *w, ULONG close_id, Object *ok)
{
    DoMethod(app, OM_ADDMEMBER, (IPTR)w);
    DoMethod(w, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             app, 2, MUIM_Application_ReturnID, close_id);
    if (ok) DoMethod(ok, MUIM_Notify, MUIA_Pressed, FALSE,
                     app, 2, MUIM_Application_ReturnID, close_id);
    set(w, MUIA_Window_Open, TRUE);
}

static void do_about(void)
{
    static char ver[80];
    Object *logo = NULL, *ok, *bt;
    if (w_about) { DoMethod(w_about, MUIM_Window_ToFront); return; }
    /* the logo has 256 colours: on a screen with fewer it is unreadable */
    if (screen_depth() >= 8)
        logo = picture(logo_body, logo_colors, LOGO_W, LOGO_H, LOGO_DEPTH,
                       LOGO_COMPRESSION, LOGO_MASKING, -1);
    scopy(ver, verstag + 6, sizeof(ver));          /* without "$VER: " */
    bt = mkbutton("Special _Boing Thanks");
    w_about = WindowObject,
        MUIA_Window_Title, (IPTR)"About NFSPrefs",
        MUIA_Window_RefWindow, (IPTR)win,
        MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered,
        MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
        WindowContents, VGroup,
            logo ? Child : TAG_IGNORE, (IPTR)logo,
            Child, ctext("\33bNFSPrefs"),
            Child, ctext(ver),
            Child, ctext("Version: NG-nfs-handler " PKG_VERSION),
            Child, ctext("by \33bVagaPPC\33n (Benedetto Lorello)"),
            Child, ctext("GNU Lesser General Public License 2.1"),
            Child, ctext("Mail: vagappc@yahoo.it"),
            Child, ctext("Ko-fi: https://ko-fi.com/vagappc"),
            Child, HGroup, Child, HSpace(0), Child, bt, Child, HSpace(0), End,
            Child, ok_row(&ok),
            End,
        End;
    if (!w_about) return;
    DoMethod(bt, MUIM_Notify, MUIA_Pressed, FALSE,
             app, 2, MUIM_Application_ReturnID, ID_THANKS);
    open_window(w_about, ID_ABOUT_CLOSE, ok);
}

static void do_thanks(void)
{
    static char nick[4][32];
    Object *t[8], *list, *ok;
    unsigned i;
    if (w_thanks) { DoMethod(w_thanks, MUIM_Window_ToFront); return; }
    /* a group cannot be empty in MUI 3.8: the four rows go in at once */
    for (i = 0; i < 4; i++) {
        snprintf(nick[i], sizeof(nick[i]), "\33b%s", thanks[i].nick);
        t[2 * i]     = TextObject, MUIA_Text_Contents, (IPTR)nick[i], End;
        t[2 * i + 1] = TextObject, MUIA_Text_Contents, (IPTR)thanks[i].why, End;
    }
    list = ColGroup(2), MUIA_Group_VertSpacing, 6,
        Child, t[0], Child, t[1], Child, t[2], Child, t[3],
        Child, t[4], Child, t[5], Child, t[6], Child, t[7],
        End;
    if (!list) return;
    w_thanks = WindowObject,
        MUIA_Window_Title, (IPTR)"Special Boing Thanks",
        MUIA_Window_RefWindow, (IPTR)(w_about ? w_about : win),
        MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered,
        MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
        WindowContents, VGroup,
            Child, picture(ball_body, ball_colors, BALL_W, BALL_H, BALL_DEPTH,
                           0, 2, 0),
            Child, ctext("\33bSpecial Boing Thanks"),
            Child, list,
            Child, ok_row(&ok),
            End,
        End;
    if (!w_thanks) return;
    open_window(w_thanks, ID_THANKS_CLOSE, ok);
}

static Object *build_app(void)
{
    static const char *pages[] = { "Volume", "Advanced", NULL };
    static const char *nlab[N_MAX] = { "UID", "GID", "Timeout (s)", "RSIZE", "WSIZE",
                                       "PAR", "Notify poll (s)", "UMASK",
                                       "Stack size", "Priority" };
    static const char *nacc[N_MAX] = { "0123456789", "0123456789", "0123456789",
                                       "0123456789", "0123456789", "0123456789",
                                       "0123456789", "01234567", "0123456789",
                                       "-0123456789" };
    Object *exp_lv = NULL, *g_list, *g_vol, *g_adv, *g_reg, *g_bot, *o;
    int i;

    exp_open_hook.h_Entry = (HOOKFUNC)HookEntry;
    exp_open_hook.h_SubEntry = (HOOKFUNC)exp_open_func;
    exp_close_hook.h_Entry = (HOOKFUNC)HookEntry;
    exp_close_hook.h_SubEntry = (HOOKFUNC)exp_close_func;
    srv_open_hook.h_Entry = (HOOKFUNC)HookEntry;
    srv_open_hook.h_SubEntry = (HOOKFUNC)srv_open_func;
    srv_close_hook.h_Entry = (HOOKFUNC)HookEntry;
    srv_close_hook.h_SubEntry = (HOOKFUNC)srv_close_func;

    /* built piece by piece, with a log line for each (MorphOS tests) */
    dlog("build: numbers");
    for (i = 0; i < N_MAX; i++) s_num[i] = mkstring(SLEN - 1, nacc[i], 0);
    dlog("build: strings");
    s_dev = mkstring(30, NULL, 'e');
    s_server = mkstring(127, NULL, 's');
    s_export = mkstring(255, NULL, 'x');
    s_volume = mkstring(31, NULL, 'o');
    s_log = mkstring(127, NULL, 0);
    s_extra = mkstring(255, NULL, 0);
    s_tz = mkstring(63, NULL, 0);
    dlog("build: cycles");
    cy_sync = mkcycle(sync_lab);
    cy_case = mkcycle(case_lab);
    cy_charset = mkcycle(charset_lab);
    cy_tz = mkcycle(tz_lab);
    dlog("build: checkmarks");
    c_ro = KeyCheckMark(FALSE, 'r');
    c_boot = KeyCheckMark(FALSE, 'b');
    c_meta = KeyCheckMark(TRUE, 'm');
    c_fsdb = KeyCheckMark(FALSE, 'f');
    c_hard = KeyCheckMark(FALSE, 'h');
    dlog("build: buttons");
    b_new = mkbutton("_New");
    b_mount = mkbutton("_Mount");
    b_unmount = mkbutton("_Unmount");
    b_delete = mkbutton("_Delete");
    b_save = mkbutton("S_ave");
    b_quit = mkbutton("_Quit");
    dlog("build: lists");
    lst = ListObject, InputListFrame, End;
    exp_list = ListObject,
        InputListFrame,
        MUIA_List_ConstructHook, MUIV_List_ConstructHook_String,
        MUIA_List_DestructHook, MUIV_List_DestructHook_String,
        End;
    dlog("build: listviews");
    o = ListviewObject, MUIA_CycleChain, TRUE, MUIA_Listview_List, lst, End;
    exp_lv = ListviewObject, MUIA_Listview_List, exp_list, End;
    dlog("build: popup");
    pop_export = PopobjectObject,
        MUIA_Popstring_String, s_export,
        MUIA_Popstring_Button, PopButton(MUII_PopUp),
        MUIA_Popobject_StrObjHook, (IPTR)&exp_open_hook,
        MUIA_Popobject_ObjStrHook, (IPTR)&exp_close_hook,
        MUIA_Popobject_Object, exp_lv,
        End;
    srv_list = ListObject,
        InputListFrame,
        MUIA_List_ConstructHook, MUIV_List_ConstructHook_String,
        MUIA_List_DestructHook, MUIV_List_DestructHook_String,
        End;
    srv_lv = ListviewObject, MUIA_Listview_List, srv_list, End;
    pop_server = PopobjectObject,
        MUIA_Popstring_String, s_server,
        MUIA_Popstring_Button, PopButton(MUII_PopUp),
        MUIA_Popobject_StrObjHook, (IPTR)&srv_open_hook,
        MUIA_Popobject_ObjStrHook, (IPTR)&srv_close_hook,
        MUIA_Popobject_Object, srv_lv,
        End;
    dlog("build: list group");
    g_list = VGroup, GroupFrameT("NFS volumes (* = mounted)"),
        Child, o,
        Child, HGroup, MUIA_Group_SameSize, TRUE,
            Child, b_new, Child, b_mount, Child, b_unmount, Child, b_delete,
            End,
        End;
    dlog("build: volume page");
    g_vol = ColGroup(2),
        Child, label("Device", 'e'),
        Child, HGroup, Child, s_dev, Child, HSpace(0), End,
        Child, label("Server", 's'),
        Child, pop_server,
        Child, label("Export", 'x'),
        Child, pop_export,
        Child, label("Volume", 'o'),
        Child, HGroup, Child, s_volume, Child, HSpace(0), End,
        Child, HSpace(0),
        Child, HGroup,
            Child, c_ro,
            Child, KeyLabel1("Read only", 'r'),
            Child, HSpace(16),
            Child, c_boot,
            Child, KeyLabel1("Mount at boot", 'b'),
            Child, HSpace(0),
            End,
        Child, HVSpace,
        Child, HVSpace,
        End;
    dlog("build: advanced page");
    g_adv = VGroup,
        Child, ColGroup(4),
            Child, Label2(nlab[N_UID]),     Child, s_num[N_UID],
            Child, Label2("SYNC"),          Child, cy_sync,
            Child, Label2(nlab[N_GID]),     Child, s_num[N_GID],
            Child, Label2("CASE"),          Child, cy_case,
            Child, Label2(nlab[N_TIMEOUT]), Child, s_num[N_TIMEOUT],
            Child, Label2("CHARSET"),       Child, cy_charset,
            Child, Label2(nlab[N_RSIZE]),   Child, s_num[N_RSIZE],
            Child, Label2(nlab[N_STACK]),   Child, s_num[N_STACK],
            Child, Label2(nlab[N_WSIZE]),   Child, s_num[N_WSIZE],
            Child, Label2(nlab[N_PRI]),     Child, s_num[N_PRI],
            Child, Label2(nlab[N_PAR]),     Child, s_num[N_PAR],
            Child, Label2("Log file"),      Child, s_log,
            Child, Label2(nlab[N_NOTIFY]),  Child, s_num[N_NOTIFY],
            Child, KeyLabel1("Amiga metadata", 'm'),
            Child, HGroup, Child, c_meta, Child, HSpace(0), End,
            Child, Label2(nlab[N_UMASK]),   Child, s_num[N_UMASK],
            Child, KeyLabel1("Also _UAEFSDB.___", 'f'),
            Child, HGroup, Child, c_fsdb, Child, HSpace(0), End,
            Child, HSpace(0),               Child, HSpace(0),
            Child, KeyLabel1("Hard mount", 'h'),
            Child, HGroup, Child, c_hard, Child, HSpace(0), End,
            End,
        Child, HGroup,
            Child, Label2("Time zone"), Child, cy_tz, Child, s_tz,
            End,
        Child, HGroup, Child, Label2("Other options"), Child, s_extra, End,
        Child, HVSpace,
        End;
    dlog("build: bottom");
    g_bot = HGroup, Child, b_save, Child, HSpace(0), Child, b_quit, End;

    /* "NFSPrefs STEP n": only part of the window, to find what MorphOS
     * does not like: 1 = buttons only, 2 = + volume list, 3 = + volume
     * page, 4 = + advanced page, 5 (default) = everything with the tabs */
    switch (step) {
    case 1:  g_reg = NULL; g_list = NULL; break;
    case 2:  g_reg = NULL; break;
    case 3:  g_reg = g_vol; break;
    case 4:  g_reg = g_adv; break;
    default:
        dlog("build: register %lx %lx", (long)g_vol, (long)g_adv);
        g_reg = RegisterGroup(pages),
            MUIA_Register_Frame, TRUE,
            MUIA_CycleChain, TRUE,
            Child, g_vol,
            Child, g_adv,
            End;
    }
    dlog("build: window, step %ld: %lx %lx %lx", (long)step, (long)g_list, (long)g_reg,
         (long)g_bot);
    win = WindowObject,
        MUIA_Window_Title, (IPTR)"NFSPrefs",
        MUIA_Window_ID, MAKE_ID('N','F','S','P'),
        WindowContents, VGroup,
            g_list ? Child : TAG_IGNORE, (IPTR)g_list,
            g_reg ? Child : TAG_IGNORE, (IPTR)g_reg,
            Child, g_bot,
            End,
        End;
    dlog("build: application %lx", (long)win);
    app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"NFSPrefs",
        MUIA_Application_Version, (IPTR)verstag,
        MUIA_Application_Copyright, (IPTR)"(C) 2026 VagaPPC, LGPL-2.1",
        MUIA_Application_Author, (IPTR)"VagaPPC (Benedetto Lorello)",
        MUIA_Application_Description, (IPTR)"NG-nfs-handler volumes",
        MUIA_Application_Base, (IPTR)"NFSPREFS",
        MUIA_Application_Menustrip, (IPTR)MUI_MakeObject(MUIO_MenustripNM, (IPTR)menu_nm, 0),
        SubWindow, win,
        End;
    dlog("build: done, app %lx", (long)app);
    if (!app) return NULL;

    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
    DoMethod(b_quit, MUIM_Notify, MUIA_Pressed, FALSE,
             app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
    DoMethod(b_new, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_NEW);
    DoMethod(b_mount, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_MOUNT);
    DoMethod(b_unmount, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_UNMOUNT);
    DoMethod(b_delete, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_DELETE);
    DoMethod(b_save, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_SAVE);
    DoMethod(lst, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
             app, 2, MUIM_Application_ReturnID, ID_LIST);
    DoMethod(cy_tz, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
             app, 2, MUIM_Application_ReturnID, ID_TZCY);
    DoMethod(s_tz, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime,
             app, 2, MUIM_Application_ReturnID, ID_TZSTR);
    set(c_meta, MUIA_ShortHelp, (IPTR)"Keep protection bits, comments and dates\n"
        "in .uaem files, like the Amiga emulators");
    set(c_fsdb, MUIA_ShortHelp, (IPTR)"Also write _UAEFSDB.___ files (old E-UAE format).\n"
        "They are always read; off is faster");
    set(c_hard, MUIA_ShortHelp, (IPTR)"HARD=YES: when the server does not answer,\n"
        "wait without limit instead of failing after TIMEOUT");
    /* _UAEFSDB.___ only makes sense with the metadata on */
    DoMethod(c_meta, MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
             c_fsdb, 3, MUIM_Set, MUIA_Disabled, MUIV_NotTriggerValue);
    set(s_tz, MUIA_ShortHelp, (IPTR)"POSIX TZ string; empty = time zone of the system");
    /* double click in the export list = choose */
    DoMethod(exp_lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE,
             pop_export, 2, MUIM_Popstring_Close, TRUE);
    DoMethod(srv_lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE,
             pop_server, 2, MUIM_Popstring_Close, TRUE);
    return app;
}

static void main_loop(void)
{
    ULONG sigs = 0;
    LONG id;

    while ((id = DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs))
           != MUIV_Application_ReturnID_Quit) {
        switch (id) {
        case ID_LIST:    do_list(); break;
        case ID_NEW:     do_new(); break;
        case ID_MOUNT:   do_mount(); break;
        case ID_UNMOUNT: do_unmount(); break;
        case ID_DELETE:  do_delete(); break;
        case ID_SAVE:    do_save(); break;
        case ID_TZCY:    do_tz_cycle(); break;
        case ID_TZSTR:   do_tz_string(); break;
        case ID_ABOUT:   do_about(); break;
        case ID_THANKS:  do_thanks(); break;
        case ID_ABOUT_CLOSE:  close_window(&w_about); break;
        case ID_THANKS_CLOSE: close_window(&w_thanks); break;
        case ID_ABOUT_MUI:    DoMethod(app, MUIM_Application_AboutMUI, (IPTR)win); break;
        case ID_MUI_SETTINGS: DoMethod(app, MUIM_Application_OpenConfigWindow, 0); break;
        }
        if (sigs) {
            sigs = Wait(sigs | SIGBREAKF_CTRL_C);
            if (sigs & SIGBREAKF_CTRL_C) break;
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
    if (msg[0]) ask("*Continue", msg);
}

/* no MUI: a plain Intuition requester */
static void no_mui(void)
{
    struct EasyStruct es;
    es.es_StructSize   = sizeof(es);
    es.es_Flags        = 0;
    es.es_Title        = (UBYTE *)"NFSPrefs";
    es.es_TextFormat   = (UBYTE *)"NFSPrefs needs MUI 3.8 or newer\n"
                                  "(muimaster.library V19).\n\n"
                                  "MUI 5 is free: aminet.net/package/util/libs/MUI";
    es.es_GadgetFormat = (UBYTE *)"OK";
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

/* arguments of main, for real_main (called with no arguments: nothing
 * may be pushed on the new stack and popped on the old one) */
static int g_argc;
static char **g_argv;
static int __attribute__((noinline)) real_main(void);

/* A bigger stack for libnfs and MUI, with exec StackSwap(). Not with
 * libnix swapstack.o: it moves the stack by hand, and under MorphOS the
 * 68k program then froze the system at random (stage 2 tests). Between
 * the two StackSwap() calls only static variables are used. */
#define STACK_WANT 65536

/* stack seen at start, for the debug log */
static ULONG st_task, st_proc, st_cli, st_swapped;

int main(int argc, char **argv)
{
    static struct StackSwapStruct sss;
    static int s_rc;
    static APTR mem;
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = BADDR(me->pr_CLI);

    g_argc = argc;
    g_argv = argv;
    st_task = (ULONG)me->pr_Task.tc_SPUpper - (ULONG)me->pr_Task.tc_SPLower;
    st_proc = me->pr_StackSize;
    st_cli = cli ? cli->cli_DefaultStack * 4 : 0;
    /* always our own stack: under MorphOS tc_SPLower/tc_SPUpper do not
     * tell the size of the 68k stack, so it cannot be checked */
    if (!(mem = AllocMem(STACK_WANT, MEMF_ANY)))
        return real_main();
    st_swapped = 1;
    sss.stk_Lower = mem;
    sss.stk_Upper = (ULONG)mem + STACK_WANT;
    sss.stk_Pointer = (APTR)sss.stk_Upper;
    StackSwap(&sss);
    s_rc = real_main();
    StackSwap(&sss);
    FreeMem(mem, STACK_WANT);
    return s_rc;
}

static int real_main(void)
{
    int argc = g_argc;
    char **argv = g_argv;
    ULONG open = FALSE;
    int rc = 20;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase) return rc;
    if (!(MUIMasterBase = OpenLibrary((STRPTR)MUIMASTER_NAME, 19))) {
        no_mui();
        goto out;
    }

    if (argc > 2 && ieq(argv[1], "STEP")) {
        step = atoi(argv[2]);
        argc = 1;
    }
    if (argc > 1 && ieq(argv[1], "DEBUG")) {
        BPTR f;
        scopy(dbgfile, argc > 2 ? argv[2] : "RAM:NFSPrefs.log", sizeof(dbgfile));
        if ((f = Open((STRPTR)dbgfile, MODE_NEWFILE))) Close(f);
        else dbgfile[0] = 0;
        prefs_set_log(dlog);
        dlog("%s", verstag + 6);
    }
    sysid = detect_system();
    dlog("system: %s, exec %ld, MUI %ld", sysname[sysid],
         (long)SysBase->LibNode.lib_Version, (long)MUIMasterBase->lib_Version);
    dlog("stack: task %lu, process %lu, cli %lu, swapped to %lu: %s",
         st_task, st_proc, st_cli, (ULONG)STACK_WANT, st_swapped ? "yes" : "no");

    if (!build_app()) {
        struct EasyStruct es;
        dlog("cannot create the MUI application, MUI error %ld", (long)MUI_Error());
        es.es_StructSize = sizeof(es);
        es.es_Flags = 0;
        es.es_Title = (UBYTE *)"NFSPrefs";
        es.es_TextFormat = (UBYTE *)"Cannot create the MUI interface.";
        es.es_GadgetFormat = (UBYTE *)"OK";
        EasyRequestArgs(NULL, &es, NULL, NULL);
        goto out;
    }
    set(win, MUIA_Window_Open, TRUE);
    get(win, MUIA_Window_Open, &open);
    if (!open) {
        static char msg[100];
        LONG e = MUI_Error();
        dlog("cannot open the window, MUI error %ld", (long)e);
        sprintf(msg, "Cannot open the window (step %ld, MUI error %ld).", (long)step, (long)e);
        ask("*OK", msg);
        goto out;
    }
    list_refresh(NULL);
    startup_checks();
    do_new();
    main_loop();
    set(win, MUIA_Window_Open, FALSE);
    rc = 0;

out:
    prefs_net_exit();
    if (app) MUI_DisposeObject(app);
    if (MUIMasterBase) CloseLibrary(MUIMasterBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
