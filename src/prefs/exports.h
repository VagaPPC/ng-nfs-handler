/* NFSPrefs -- list of the exports of an NFS server (see exports.c) */
#ifndef NFSPREFS_EXPORTS_H
#define NFSPREFS_EXPORTS_H

/* Fills buf with the export paths, each ending with 0, the list ending with
 * an empty string. Returns how many, or -1 with *err set. */
int  prefs_get_exports(const char *server, int timeout_ms,
                       char *buf, int bufsize, const char **err);
/* NFS servers on the local network (broadcast to the portmapper): lines
 * "IP name" (name may be missing), same format as above */
int  prefs_find_servers(int wait_ms, char *buf, int bufsize, const char **err);
void prefs_net_exit(void);
/* Debug log for every step of the network code (NULL = off) */
void prefs_set_log(void (*f)(const char *fmt, ...));

#endif
