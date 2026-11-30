/* NFSPrefs -- the part without a user interface (see core.c) */
#ifndef NFSPREFS_CORE_H
#define NFSPREFS_CORE_H

#include <exec/types.h>
#include <stddef.h>

enum { SYS_OS3, SYS_OS4, SYS_MOS, SYS_AROS };
extern int sysid;
extern const char *sysname[];

#define DIR_BOOT    "DEVS:DOSDrivers"
#define DIR_STORAGE "SYS:Storage/DOSDrivers"
#define TMP_DIR     "T:NFSPrefs"
#define TMP_OUT     "T:NFSPrefs.out"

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

extern const char *sync_lab[], *case_lab[], *charset_lab[];

typedef struct {
    char   label[160];          /* row of the list, set by the interface */
    char   dev[32];
    char   path[160];           /* "" = mounted, no file */
    BOOL   boot, mounted;
    Config cfg;
} Entry;

#define MAXENT 64
extern Entry ent[MAXENT];
extern int   nent;

/* debug log, on when dbgfile is set ("NFSPrefs DEBUG [file]") */
extern char dbgfile[256];
void dlog(const char *fmt, ...);

int   detect_system(void);
BOOL  exists(const char *path);
BOOL  ieq(const char *a, const char *b);
void  scopy(char *d, const char *s, size_t n);
char *trim(char *s);
void  cat(char *d, size_t n, const char *s);

void  default_config(Config *c);
void  fill_defaults(Config *c);
const char *write_mountlist(const char *path, const Config *c);
const char *validate(const char *dev, const Config *c);

void  scan_all(void);
BOOL  dev_mounted(const char *dev);
Entry *find_dev(const char *dev);
void  free_dev(char *d);

extern char cmdout[512];
LONG  run_cmd(const char *cmd);
BOOL  make_dir(const char *path);
void  new_icon(const char *path);

#endif
