/*
 * NFSPrefs -- list of the exports of an NFS server (MOUNT protocol, libnfs)
 *
 * Kept apart from nfsprefs.c: it is compiled with the libnfs flags and
 * headers (aros_compat.h), the GUI with the plain Amiga ones.
 *
 * The wait for the answer is our own loop (not mount_getexports_timeout),
 * so every step can go to the debug log.
 *
 * Also the search for servers: an RPC call to the portmapper (UDP port
 * 111) sent in broadcast, written by hand (nfs_find_local_servers of
 * libnfs needs getifaddrs, missing on the Amiga stacks).
 *
 * License: LGPL-2.1
 * Copyright (C) 2026 VagaPPC (Benedetto Lorello)
 */
#include "aros_compat.h"

#include <string.h>
#include <stdio.h>
#include <dos/dos.h>
#include <proto/dos.h>
#include <nfsc/libnfs.h>
#include <nfsc/libnfs-raw.h>
#include "libnfs-raw-mount.h"

#include "exports.h"

struct exp_state {
    int   done, status, count, used, bufsize;
    char *buf;
};

static void (*plog)(const char *fmt, ...);
#define LOG(...) do { if (plog) plog(__VA_ARGS__); } while (0)
#define PLOG LOG

void prefs_set_log(void (*f)(const char *fmt, ...)) { plog = f; }

static void exports_cb(struct rpc_context *rpc, int status, void *data,
                       void *private_data)
{
    struct exp_state *st = private_data;
    exports e;

    LOG("  callback: status %ld", (long)status);
    st->done = 1;
    st->status = status;
    if (status != 0) {
        LOG("  error: %s", rpc_get_error(rpc));
        return;
    }
    for (e = *(exports *)data; e; e = e->ex_next) {
        int n = strlen(e->ex_dir) + 1;
        if (st->used + n + 1 > st->bufsize) break;
        memcpy(st->buf + st->used, e->ex_dir, n);
        st->used += n;
        st->count++;
    }
    st->buf[st->used] = 0;               /* list ends with an empty string */
}

int prefs_get_exports(const char *server, int timeout_ms,
                      char *buf, int bufsize, const char **err)
{
    struct exp_state st;
    struct rpc_context *rpc;
    struct pollfd pfd;
    int loops = 0, ret;

    *err = NULL;
    buf[0] = buf[1] = 0;
    memset(&st, 0, sizeof(st));
    st.buf = buf;
    st.bufsize = bufsize;

    LOG("exports: opening bsdsocket.library");
    if (amiga_socket_init()) {
        *err = "bsdsocket.library is not available:\nstart your TCP/IP stack first.";
        return -1;
    }
    LOG("exports: rpc_init_context");
    if (!(rpc = rpc_init_context())) {
        *err = "Out of memory.";
        return -1;
    }
    rpc_set_timeout(rpc, timeout_ms);
    LOG("exports: mount_getexports_async(%s)", server);
    if (mount_getexports_async(rpc, server, exports_cb, &st) != 0) {
        LOG("  failed: %s", rpc_get_error(rpc));
        rpc_destroy_context(rpc);
        *err = "Cannot reach the server: check the name or address.";
        return -1;
    }
    /* safety net, in case libnfs never calls back */
    while (!st.done && loops < timeout_ms / 100 + 50) {
        pfd.fd = rpc_get_fd(rpc);
        pfd.events = rpc_which_events(rpc);
        pfd.revents = 0;
        if (loops < 50) LOG("  loop %ld: fd %ld events %lx", (long)loops,
                            (long)pfd.fd, (unsigned long)pfd.events);
        ret = poll(&pfd, 1, 100);
        if (loops < 50) LOG("  poll %ld revents %lx", (long)ret,
                            (unsigned long)pfd.revents);
        if (rpc_service(rpc, ret < 0 ? -1 : pfd.revents) < 0) {
            LOG("  rpc_service failed: %s", rpc_get_error(rpc));
            break;
        }
        loops++;
    }
    LOG("exports: done after %ld loops, status %ld, %ld exports",
        (long)loops, (long)st.status, (long)st.count);
    rpc_destroy_context(rpc);
    LOG("exports: context freed");
    if (!st.done || st.status != 0) {
        *err = "No answer from the server.\n\n"
               "Check the name or address, and that the NFS server\n"
               "(rpcbind and mountd) is running.";
        return -1;
    }
    return st.count;
}

/* ---------------------------------------------------- server search -- */

#define MAXSRV 32

static LONG ms_now(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (ds.ds_Minute * 60 + ds.ds_Tick / TICKS_PER_SECOND) * 1000 +
           (ds.ds_Tick % TICKS_PER_SECOND) * (1000 / TICKS_PER_SECOND);
}

int prefs_find_servers(int wait_ms, char *buf, int bufsize, const char **err)
{
    static struct in_addr found[MAXSRV];
    ULONG req[14], rep[64];
    struct sockaddr_in to, from;
    struct pollfd pfd;
    socklen_t fl;
    ULONG xid = 0x4E465350UL ^ (ULONG)ms_now();     /* "NFSP" */
    LONG start, now;
    int s, on = 1, n, i, nfound = 0, used = 0, sent = 0;

    *err = NULL;
    buf[0] = buf[1] = 0;
    if (amiga_socket_init()) {
        *err = "bsdsocket.library is not available:\nstart your TCP/IP stack first.";
        return -1;
    }
    if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
        *err = "Cannot create a network socket.";
        return -1;
    }
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (void *)&on, sizeof(on));

    /* PMAPPROC_GETPORT(MOUNT v3, TCP): only NFS servers have mountd */
    req[0] = htonl(xid);
    req[1] = htonl(0);              /* CALL */
    req[2] = htonl(2);              /* RPC version */
    req[3] = htonl(100000);         /* portmapper */
    req[4] = htonl(2);
    req[5] = htonl(3);              /* GETPORT */
    req[6] = req[7] = 0;            /* AUTH_NULL credentials */
    req[8] = req[9] = 0;            /* AUTH_NULL verifier */
    req[10] = htonl(100005);        /* MOUNT */
    req[11] = htonl(3);
    req[12] = htonl(6);             /* TCP */
    req[13] = 0;
    memset(&to, 0, sizeof(to));
    to.sin_len = sizeof(to);
    to.sin_family = AF_INET;
    to.sin_port = htons(111);
    to.sin_addr.s_addr = htonl(INADDR_BROADCAST);

    start = ms_now();
    PLOG("servers: broadcast, waiting %ld ms", (long)wait_ms);
    for (;;) {
        now = ms_now();
        if (now < start) now += 24 * 60 * 60 * 1000;      /* midnight */
        if (now - start >= wait_ms) break;
        /* sent three times (start, 1 s, 2 s): UDP can get lost */
        if (sent < 3 && now - start >= sent * 1000) {
            if (sendto(s, (void *)req, sizeof(req), 0,
                       (struct sockaddr *)&to, sizeof(to)) < 0)
                PLOG("  sendto failed, errno %ld", (long)errno);
            sent++;
        }
        pfd.fd = s;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 100) <= 0 || !(pfd.revents & POLLIN)) continue;
        fl = sizeof(from);
        n = recvfrom(s, (void *)rep, sizeof(rep), 0, (struct sockaddr *)&from, &fl);
        if (n < 28 || ntohl(rep[0]) != xid || ntohl(rep[1]) != 1 || rep[2] != 0)
            continue;
        /* verifier: flavor, length, body */
        i = 5 + ((ntohl(rep[4]) + 3) / 4);
        if (n < (i + 2) * 4 || rep[i] != 0) continue;    /* accept_stat */
        PLOG("  answer from %s: mountd port %ld", Inet_NtoA(from.sin_addr.s_addr),
             (long)ntohl(rep[i + 1]));
        if (!rep[i + 1]) continue;                       /* no mountd */
        for (i = 0; i < nfound && found[i].s_addr != from.sin_addr.s_addr; i++) ;
        if (i == nfound && nfound < MAXSRV) found[nfound++] = from.sin_addr;
    }
    close(s);

    /* names afterwards, not to slow down the collection */
    for (i = 0; i < nfound; i++) {
        char line[160];
        struct hostent *he;
        int len;
        PLOG("servers: name of %s", Inet_NtoA(found[i].s_addr));
        he = gethostbyaddr((void *)&found[i], 4, AF_INET);
        sprintf(line, "%-15s %.120s", Inet_NtoA(found[i].s_addr),
                he && he->h_name ? (char *)he->h_name : "");
        while (line[0] && line[strlen(line) - 1] == ' ') line[strlen(line) - 1] = 0;
        len = strlen(line) + 1;
        if (used + len + 1 > bufsize) break;
        memcpy(buf + used, line, len);
        used += len;
        PLOG("  %s", line);
    }
    buf[used] = 0;
    return i;
}

void prefs_net_exit(void)
{
    amiga_socket_exit();
}
