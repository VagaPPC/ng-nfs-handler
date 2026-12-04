/* Prova sull'host di src/dos/uaem.c.
 *   cc -O2 -Isrc/dos tools/uaemtest/uaemtest.c src/dos/uaem.c -o uaemtest && ./uaemtest
 */
#include <stdio.h>
#include <string.h>
#include "uaem.h"

static int bad;

static void check_uaem(const char *txt, int ok, long prot, long days, long mins,
                       long ticks, const char *comment)
{
    struct AMeta m;
    int r;
    memset(&m, 0x55, sizeof(m));
    r = uaem_parse(txt, strlen(txt), &m);
    if (r != ok || (ok && (m.prot != prot || m.days != days || m.mins != mins ||
                           m.ticks != ticks || strcmp(m.comment, comment)))) {
        printf("ERRORE '%s': r=%d prot=%02lx %ld/%ld/%ld '%s'\n", txt, r,
               ok ? m.prot : 0, ok ? m.days : 0, ok ? m.mins : 0, ok ? m.ticks : 0,
               ok ? m.comment : "");
        bad++;
    } else printf("ok   '%.50s'\n", txt);
}

static void rec(unsigned char *r, int valid, unsigned long mode, const char *an,
                const char *nn, const char *c)
{
    memset(r, 0, FSDB_RECSIZE);
    r[0] = valid;
    r[1] = mode >> 24; r[2] = mode >> 16; r[3] = mode >> 8; r[4] = mode;
    strcpy((char *)r + 5, an);
    strcpy((char *)r + 5 + 257, nn);
    strcpy((char *)r + 5 + 2 * 257, c);
}

int main(void)
{
    /* 2026-07-15 = giorno 17727 dal 1978-01-01 */
    check_uaem("----rwed 2026-07-15 14:00:00.00\n", 1, 0x00, 17727, 840, 0, "");
    check_uaem("----r-e- 2026-07-15 14:00:00.00", 1, 0x05, 17727, 840, 0, "");
    check_uaem("hspa---- 1978-01-01 00:00:01.50 commento\n", 1, 0xff, 0, 0, 75, "commento");
    check_uaem("-s--rwed 2000-02-29 23:59:59.98 con %25 e %e0 e %3f\r\n", 1, 0x40,
               8094, 1439, 59 * 50 + 49, "con % e \xe0 e ?");
    check_uaem("\xef\xbb\xbf----rwed 2026-01-15 13:00:00.00  due spazi", 1, 0, 17546, 780, 0, "due spazi");
    check_uaem("----rwed 2026-7-15 14:00:00.00", 0, 0, 0, 0, 0, "");
    check_uaem("----rwed", 0, 0, 0, 0, 0, "");
    check_uaem("", 0, 0, 0, 0, 0, "");
    check_uaem("xxxxxxxx 2026-13-15 14:00:00.00", 0, 0, 0, 0, 0, "");
    {
        unsigned char db[FSDB_RECSIZE * 3];
        struct AMeta m;
        rec(db, 0, 0x01, "vecchio", "vecchio", "cancellato");
        rec(db + FSDB_RECSIZE, 1, 0x41, "pippo", "pippo", "nota E-UAE");
        rec(db + 2 * FSDB_RECSIZE, 1, 0x05, "Caf\xe9", "Caf\xc3\xa9", "");
        if (fsdb_find(db, sizeof(db), "vecchio", &m)) { printf("ERRORE record non valido trovato\n"); bad++; }
        if (!fsdb_find(db, sizeof(db), "pippo", &m) || m.prot != 0x41 || strcmp(m.comment, "nota E-UAE")) {
            printf("ERRORE pippo\n"); bad++;
        } else printf("ok   fsdb pippo\n");
        if (!fsdb_find(db, sizeof(db), "Caf\xc3\xa9", &m) || m.prot != 0x05) { printf("ERRORE Cafe\n"); bad++; }
        else printf("ok   fsdb Cafe\n");
        if (fsdb_find(db, sizeof(db), "pip", &m) || fsdb_find(db, sizeof(db) - 1, "Caf\xc3\xa9", &m)) {
            printf("ERRORE prefisso/troncato\n"); bad++;
        }
    }
    {
        static const struct { const char *n; int side, base; } t[] = {
            { "a.uaem", 1, 1 }, { "A.UAEM", 1, -1 }, { "a.uaem.tmp", 1, -1 },
            { "_UAEFSDB.___", 1, -1 }, { "_uaefsdb.___", 0, -1 }, { ".uaem", 1, -1 },
            { "uaem", 0, -1 }, { "file.txt", 0, -1 }, { NULL, 0, 0 } };
        int i;
        for (i = 0; t[i].n; i++)
            if (meta_is_sidecar(t[i].n) != t[i].side || uaem_base_len(t[i].n) != t[i].base) {
                printf("ERRORE nome %s: %d %d\n", t[i].n, meta_is_sidecar(t[i].n), uaem_base_len(t[i].n));
                bad++;
            }
    }
    /* scrittura: formato e ritorno */
    {
        struct AMeta m, b;
        char line[300];
        int len;
        memset(&m, 0, sizeof(m));
        m.prot = 0xa5;                              /* h-p-r-e- */
        m.days = 17727; m.mins = 840; m.ticks = 37 * 50 + 49;
        strcpy(m.comment, "a%b*c\xe0 fine.");
        len = uaem_format(line, sizeof(line), &m);
        if (strcmp(line, "h-p-r-e- 2026-07-15 14:00:37.98 a%25b%2ac%e0 fine%2e\n") ||
            len != (int)strlen(line)) { printf("ERRORE formato: %s", line); bad++; }
        else printf("ok   formato %s", line);
        if (!uaem_parse(line, len, &b) || b.prot != m.prot || b.days != m.days ||
            b.mins != m.mins || b.ticks != m.ticks || strcmp(b.comment, m.comment)) {
            printf("ERRORE ritorno\n"); bad++;
        } else printf("ok   ritorno\n");
        m.comment[0] = 0; m.prot = 0;
        len = uaem_format(line, sizeof(line), &m);
        if (strcmp(line, "----rwed 2026-07-15 14:00:37.98\n")) { printf("ERRORE senza commento: %s", line); bad++; }
    }
    {
        static const struct { long prot; const char *c; int dir, need; } t[] = {
            { 0x00, "", 0, 0 }, { 0x05, "", 0, 0 }, { 0x05, "", 1, 1 }, { 0x00, "x", 0, 1 },
            { 0x10, "", 0, 1 }, { 0x01, "", 0, 1 }, { 0x02, "", 0, 0 }, { 0x0f, "", 0, 0 },
            { 0x04, "", 0, 1 }, { 0x0a, "", 0, 0 }, { 0x02, "", 1, 1 },
            { 0x40, "", 1, 1 }, { 0, NULL, 0, 0 } };
        int i;
        for (i = 0; t[i].c; i++) {
            struct AMeta m;
            memset(&m, 0, sizeof(m));
            m.prot = t[i].prot;
            strcpy(m.comment, t[i].c);
            if (meta_needed(&m, t[i].dir) != t[i].need) {
                printf("ERRORE needed %02lx '%s' dir=%d\n", t[i].prot, t[i].c, t[i].dir); bad++;
            }
        }
    }
    {
        unsigned char db[FSDB_RECSIZE * 2];
        struct AMeta m;
        fsdb_record(db, 0, 0x11, "x", "x", "vecchio");
        fsdb_record(db + FSDB_RECSIZE, 1, 0x40000041L, "Caf\xe9", "Caf\xc3\xa9", "nota");
        if (fsdb_find_off(db, sizeof(db), "x", 1) != -1 || fsdb_find_off(db, sizeof(db), "x", 0) != 0 ||
            fsdb_count_valid(db, sizeof(db)) != 1 ||
            !fsdb_find(db, sizeof(db), "Caf\xc3\xa9", &m) || m.prot != 0x40000041L ||
            strcmp(m.comment, "nota") || strcmp((char *)db + FSDB_RECSIZE + 5, "Caf\xe9")) {
            printf("ERRORE record\n"); bad++;
        } else printf("ok   record\n");
    }
    printf("%d errori\n", bad);
    return bad != 0;
}
