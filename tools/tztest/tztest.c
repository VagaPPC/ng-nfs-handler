/* Prova sull'host di src/dos/tz.c contro la libc (glibc, tzset/localtime).
 *   cc -O2 -Isrc/dos tools/tztest/tztest.c src/dos/tz.c -o tztest && ./tztest
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "tz.h"

static const char *zones[] = {
    "CET-1CEST,M3.5.0,M10.5.0/3",          /* Europa centrale */
    "GMT0BST,M3.5.0/1,M10.5.0",            /* Regno Unito */
    "EST5EDT,M3.2.0,M11.1.0",              /* USA est */
    "XPT8XPD",                             /* regole predefinite */
    "AEST-10AEDT,M10.1.0,M4.1.0/3",        /* Australia (emisfero sud) */
    "NZST-12NZDT,M9.5.0,M4.1.0/3",
    "<-03>3",                              /* fisso, nome tra <> */
    "IST-5:30",                            /* India, mezz'ora */
    "<+0545>-5:45",                        /* Nepal */
    "EET-2EEST,M3.5.0/3,M10.5.0/4",
    "<-02>2<-01>,M3.5.0/-1,M10.5.0/0",     /* Groenlandia, ora negativa */
    "WET0WEST,J60/1,J300/2",
    "XXX3YYY,0/2,200/2",
    "UTC0",
    NULL
};

int main(void)
{
    int z, bad = 0, total = 0;
    char d[80];
    for (z = 0; zones[z]; z++) {
        long long t;
        int zbad = 0;
        if (!tz_set(zones[z])) { printf("PARSE FAIL %s\n", zones[z]); bad++; continue; }
        /* senza regole glibc userebbe il database (storico vero):
         * le predefinite si confrontano scritte per esteso */
        setenv("TZ", strcmp(zones[z], "XPT8XPD") ? zones[z] : "XPT8XPD,M3.2.0,M11.1.0", 1);
        tzset();
        tz_describe(d, sizeof d);
        /* 1978..2110 ogni 7 ore e 13 minuti (passa per tutti i cambi) */
        for (t = 252460800LL; t < 4300000000LL; t += 7 * 3600 + 13 * 60) {
            time_t tt = (time_t)t;
            struct tm tm;
            long off;
            localtime_r(&tt, &tm);
            off = tz_offset_utc(t);
            total++;
            if (off != tm.tm_gmtoff) {
                if (zbad++ < 3) printf("  %s t=%lld: tz %ld libc %ld\n", zones[z], t, off, tm.tm_gmtoff);
            } else {
                long long back = tz_local_to_utc(t + off);
                if (back != t) {
                    /* ammesso solo nell'ora ripetuta */
                    if (tz_offset_utc(back) + back != t + off) {
                        if (zbad++ < 3) printf("  %s t=%lld: ritorno %lld\n", zones[z], t, back);
                    }
                }
            }
        }
        /* transizioni esatte: un secondo prima/dopo */
        for (t = 252460800LL; t < 4300000000LL; t += 3600) {
            if (tz_offset_utc(t) != tz_offset_utc(t + 3600)) {
                long long u;
                for (u = t; u <= t + 3600; u++) {
                    time_t tt = (time_t)u;
                    struct tm tm;
                    localtime_r(&tt, &tm);
                    total++;
                    if (tz_offset_utc(u) != tm.tm_gmtoff && zbad++ < 3)
                        printf("  %s cambio u=%lld: tz %ld libc %ld\n", zones[z], u, tz_offset_utc(u), tm.tm_gmtoff);
                }
            }
        }
        printf("%-34s -> %-36s %s\n", zones[z], d, zbad ? "ERRORI" : "ok");
        bad += zbad;
    }
    /* stringhe non valide */
    {
        static const char *badz[] = { "", "C", "CET", "CET-1CEST,M3.5.0", "CET-1,M3.5.0,M10.5.0",
                                      "CET-1CEST,M13.5.0,M10.5.0", "CET-1 x", "<CET-1", NULL };
        for (z = 0; badz[z]; z++)
            if (tz_set(badz[z])) { printf("ACCETTATA per errore: '%s'\n", badz[z]); bad++; }
    }
    tz_set_fixed(-3600);
    tz_describe(d, sizeof d);
    printf("fisso -3600 -> %s off=%ld\n", d, tz_offset_utc(0));
    printf("%d confronti, %d errori\n", total, bad);
    return bad != 0;
}
