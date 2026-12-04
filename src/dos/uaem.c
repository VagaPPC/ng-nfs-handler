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
    long off = fsdb_find_off(buf, len, nname, 1);
    if (off >= 0) {
        const unsigned char *r = buf + off;
        int i;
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

/* ------------------------------------------------------------- scrittura */

static void civil(long days1978, long *y, long *m, long *d)
{
    long z = days1978 + 2922 + 719468, era, doe, yoe, doy, mp;
    era = z / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yoe + era * 400 + (*m <= 2);
}

static char *put_n(char *o, long v, int digits)
{
    int i;
    for (i = digits - 1; i >= 0; i--) { o[i] = (char)('0' + v % 10); v /= 10; }
    return o + digits;
}

int uaem_format(char *out, int size, const struct AMeta *m)
{
    static const char letters[8] = { 'h', 's', 'p', 'a', 'r', 'w', 'e', 'd' };
    static const char hex[] = "0123456789abcdef";
    static const char evil[] = "%\\*?\"/|<>";
    char *o = out, *end = out + size - 1;
    long y, mo, d, sec;
    int i, n;

    for (i = 0; i < 8; i++) {
        int bit = (m->prot >> (7 - i)) & 1;
        if (i >= 4) bit = !bit;                     /* RWED: lettera = concesso */
        *o++ = bit ? letters[i] : '-';
    }
    *o++ = ' ';
    civil(m->days, &y, &mo, &d);
    o = put_n(o, y, 4); *o++ = '-'; o = put_n(o, mo, 2); *o++ = '-'; o = put_n(o, d, 2);
    *o++ = ' ';
    sec = m->ticks / 50;
    o = put_n(o, m->mins / 60, 2); *o++ = ':'; o = put_n(o, m->mins % 60, 2); *o++ = ':';
    o = put_n(o, sec, 2); *o++ = '.'; o = put_n(o, (m->ticks % 50) * 2, 2);
    n = slen(m->comment);
    if (n) {
        *o++ = ' ';
        for (i = 0; i < n && o + 3 < end; i++) {
            unsigned char c = (unsigned char)m->comment[i];
            int esc = c < 32 || c > 127 || (i == n - 1 && (c == '.' || c == ' '));
            const char *e;
            for (e = evil; *e && !esc; e++) if (*e == (char)c) esc = 1;
            if (esc) { *o++ = '%'; *o++ = hex[c >> 4]; *o++ = hex[c & 15]; }
            else *o++ = (char)c;
        }
    }
    *o++ = '\n';
    *o = 0;
    return (int)(o - out);
}

static void fld(unsigned char *d, const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) d[i] = 0;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = (unsigned char)s[i];
}

void fsdb_record(unsigned char *rec, int valid, long prot, const char *aname,
                 const char *nname, const char *comment)
{
    rec[0] = (unsigned char)(valid != 0);
    rec[1] = (unsigned char)(prot >> 24); rec[2] = (unsigned char)(prot >> 16);
    rec[3] = (unsigned char)(prot >> 8);  rec[4] = (unsigned char)prot;
    fld(rec + 5, aname, 257);
    fld(rec + 5 + 257, nname, 257);
    fld(rec + 5 + 2 * 257, comment, 81);
}

long fsdb_find_off(const unsigned char *buf, long len, const char *nname, int valid_only)
{
    long off;
    for (off = 0; off + FSDB_RECSIZE <= len; off += FSDB_RECSIZE) {
        const char *nn = (const char *)buf + off + 5 + 257;
        int i;
        if (valid_only && !buf[off]) continue;
        for (i = 0; i < 256 && nn[i] && nn[i] == nname[i]; i++) ;
        if (i < 256 && nn[i] == nname[i]) return off;
    }
    return -1;
}

int fsdb_count_valid(const unsigned char *buf, long len)
{
    long off;
    int n = 0;
    for (off = 0; off + FSDB_RECSIZE <= len; off += FSDB_RECSIZE) n += buf[off] != 0;
    return n;
}

int meta_needed(const struct AMeta *m, int isdir)
{
    long allowed = ~m->prot & 0x0f;                 /* RWED concessi */
    if (m->comment[0] || (m->prot & 0xf0)) return 1;
    if (isdir) return allowed != 0x0f;              /* cartelle: sempre rwx su Unix */
    /* File: R, W, E diventano i bit rwx del proprietario e tornano uguali
     * (unix_to_prot); D segue W. Serve il .uaem solo se W e D differiscono.
     * Un file Unix 0644 (----rw-d) ricopiato con i suoi bit non ne crea. */
    return !(allowed & 0x04) != !(allowed & 0x01);
}
