/*
 * Lettura dei metadati Amiga da .uaem e _UAEFSDB.___ (vedi uaem.h).
 * Formati verificati sui sorgenti di Amiberry (fsdb_host.cpp) ed E-UAE
 * 0.8.29 (fsdb.c, fsdb_unix.c).
 */
#include "uaem.h"

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int ends_with_nc(const char *s, int len, const char *suf, int slen)
{
    int i;
    if (len < slen) return 0;
    for (i = 0; i < slen; i++)
        if (lower((unsigned char)s[len - slen + i]) != suf[i]) return 0;
    return 1;
}

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

int meta_is_sidecar(const char *name)
{
    int n = slen(name), i;
    const char *f = FSDB_NAME;
    if (ends_with_nc(name, n, ".uaem", 5) || ends_with_nc(name, n, ".uaem.tmp", 9)) return 1;
    for (i = 0; f[i] && name[i] == f[i]; i++) ;
    return !f[i] && !name[i];
}

int uaem_base_len(const char *name)
{
    int n = slen(name);
    if (n > 5 && name[n - 5] == '.' && name[n - 4] == 'u' && name[n - 3] == 'a' &&
        name[n - 2] == 'e' && name[n - 1] == 'm')
        return n - 5;
    return -1;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = lower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* n cifre decimali esatte */
static int num(const char *p, int n, long *v)
{
    long x = 0;
    int i;
    for (i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') return 0;
        x = x * 10 + (p[i] - '0');
    }
    *v = x;
    return 1;
}

/* giorni dal 1978-01-01 */
static long amiga_days(long y, long m, long d)
{
    long era, yoe, doy, doe;
    y -= m <= 2;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468 - 2922;
}

int uaem_parse(const char *buf, long len, struct AMeta *m)
{
    static const char letters[8] = { 'h', 's', 'p', 'a', 'r', 'w', 'e', 'd' };
    const char *p = buf, *end = buf + len;
    long mode = 0, y, mo, d, h, mi, s, cs;
    int i, n;

    if (len >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
        (unsigned char)p[2] == 0xBF) p += 3;                    /* BOM UTF-8 */
    if (end - p < 8) return 0;
    for (i = 0; i < 8; i++)
        if (p[i] == letters[i]) mode |= 0x80 >> i;
    p += 8;
    while (p < end && *p == ' ') p++;
    if (end - p < 22) return 0;
    if (!num(p, 4, &y) || p[4] != '-' || !num(p + 5, 2, &mo) || p[7] != '-' ||
        !num(p + 8, 2, &d) || p[10] != ' ' || !num(p + 11, 2, &h) || p[13] != ':' ||
        !num(p + 14, 2, &mi) || p[16] != ':' || !num(p + 17, 2, &s) || p[19] != '.' ||
        !num(p + 20, 2, &cs))
        return 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return 0;
    p += 22;

    m->has   = AM_PROT | AM_DATE | AM_COMMENT;
    m->prot  = (mode ^ 0x0f) & 0xff;             /* RWED: lettera = concesso */
    m->days  = y < 1978 ? 0 : amiga_days(y, mo, d);
    m->mins  = y < 1978 ? 0 : h * 60 + mi;
    m->ticks = y < 1978 ? 0 : (s > 59 ? 59 : s) * 50 + cs / 2;
    while (p < end && *p == ' ') p++;
    for (n = 0; p < end && *p != '\r' && *p != '\n' && *p; p++) {
        int c = (unsigned char)*p;
        if (c == '%' && end - p >= 3 && hexval(p[1]) >= 0 && hexval(p[2]) >= 0) {
            c = hexval(p[1]) * 16 + hexval(p[2]);
            p += 2;
        }
        if (n < 79) m->comment[n++] = (char)c;
    }
    m->comment[n] = 0;
    return 1;
}

int fsdb_find(const unsigned char *buf, long len, const char *nname, struct AMeta *m)
{
    long off;
    for (off = 0; off + FSDB_RECSIZE <= len; off += FSDB_RECSIZE) {
        const unsigned char *r = buf + off;
        const char *nn = (const char *)r + 5 + 257;
        int i;
        if (!r[0]) continue;
        for (i = 0; i < 256 && nn[i] && nn[i] == nname[i]; i++) ;
        if (i >= 256 || nn[i] != nname[i]) continue;
        m->has  = AM_PROT | AM_COMMENT;
        m->prot = (long)(((unsigned long)r[1] << 24) | ((unsigned long)r[2] << 16) |
                         ((unsigned long)r[3] << 8) | r[4]);
        for (i = 0; i < 79 && r[5 + 2 * 257 + i]; i++)
            m->comment[i] = (char)r[5 + 2 * 257 + i];
        m->comment[i] = 0;
        return 1;
    }
    return 0;
}
