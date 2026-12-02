/*
 * Fuso orario con ora legale per data, da una stringa POSIX TZ.
 *
 *   std offset [dst [offset] [,start[/time],end[/time]]]
 *
 * std/dst: nome di 3+ lettere o <...> (es. <+03>); offset [+-]hh[:mm[:ss]]
 * a OVEST di UTC (CET-1 = un'ora a est); dst senza offset = std + 1 ora;
 * regole Jn (1-365, senza 29 febbraio), n (0-365), Mm.w.d (mese, settimana
 * 1-5 con 5 = ultima, giorno 0 = domenica); time = ora locale del cambio,
 * predefinita 02:00, anche negativa o oltre 24 (estensione POSIX 2008).
 * dst senza regole: M3.2.0,M11.1.0 (come glibc e newlib).
 *
 * Niente libc: compilato nell'handler (minilibc) e sull'host (tools/tztest).
 */
#include "tz.h"

struct tzrule {
    char type;              /* 'J', 'D' (n senza lettera), 'M' */
    int  n, m, w, d;
    long time;              /* secondi dopo la mezzanotte locale */
};

static struct {
    long std_off, dst_off;  /* secondi a EST di UTC */
    int  has_dst;
    struct tzrule start, end;
    char std[16], dst[16];
} Z;                        /* azzerato = UTC fisso */

/* ------------------------------------------------------------ calendario */

static tz_time fdiv(tz_time a, long b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

static int is_leap(long y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

/* giorni dal 1970-01-01 (algoritmo di H. Hinnant, solo per anni >= 0) */
static long days_from_civil(long y, int m, int d)
{
    long era, yoe, doy, doe;
    y -= m <= 2;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static long year_of_day(long days)
{
    long z = days + 719468, era, doe, yoe, y, doy, mp;
    era = z / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    return y + (mp >= 10);
}

static const unsigned char mdays[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };

/* giorno (dal 1970) in cui scatta la regola nell'anno y */
static long rule_day(long y, const struct tzrule *r)
{
    long jan1 = days_from_civil(y, 1, 1);
    if (r->type == 'J') return jan1 + r->n - 1 + (is_leap(y) && r->n >= 60);
    if (r->type == 'D') return jan1 + r->n;
    {
        long first = days_from_civil(y, r->m, 1);
        int  wday  = (int)((first + 4) % 7);            /* 1970-01-01 era giovedi' */
        int  dim   = mdays[r->m - 1] + (r->m == 2 && is_leap(y));
        long day   = (r->d - wday + 7) % 7 + (r->w - 1) * 7;
        while (day >= dim) day -= 7;                    /* settimana 5 = ultima */
        return first + day;
    }
}

static int is_dst(tz_time utc)
{
    long y;
    tz_time s, e;
    if (!Z.has_dst) return 0;
    y = year_of_day((long)fdiv(utc + Z.std_off, 86400));
    s = (tz_time)rule_day(y, &Z.start) * 86400 + Z.start.time - Z.std_off;
    e = (tz_time)rule_day(y, &Z.end)   * 86400 + Z.end.time   - Z.dst_off;
    if (s < e) return utc >= s && utc < e;
    return !(utc >= e && utc < s);                      /* emisfero sud */
}

long tz_offset_utc(tz_time utc) { return is_dst(utc) ? Z.dst_off : Z.std_off; }

tz_time tz_local_to_utc(tz_time local)
{
    tz_time u_dst = local - Z.dst_off, u_std = local - Z.std_off;
    if (Z.has_dst && is_dst(u_dst)) return u_dst;
    return u_std;
}

/* ----------------------------------------------------------------- parser */

static const char *p_name(const char *s, char *out)
{
    int n = 0;
    if (*s == '<') {
        for (s++; *s && *s != '>'; s++) if (n < 15) out[n++] = *s;
        if (*s != '>') return 0;
        s++;
    } else {
        while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) {
            if (n < 15) out[n++] = *s;
            s++;
        }
    }
    out[n] = 0;
    return n >= 3 ? s : 0;
}

static const char *p_num(const char *s, long *v, long max)
{
    long n = 0;
    if (*s < '0' || *s > '9') return 0;
    while (*s >= '0' && *s <= '9') {
        n = n * 10 + (*s++ - '0');
        if (n > max) return 0;
    }
    *v = n;
    return s;
}

/* [+-]hh[:mm[:ss]] in secondi (con segno) */
static const char *p_time(const char *s, long *out, long maxh)
{
    long h, m = 0, sec = 0;
    int neg = 0;
    if (*s == '+' || *s == '-') neg = *s++ == '-';
    if (!(s = p_num(s, &h, maxh))) return 0;
    if (*s == ':') {
        if (!(s = p_num(s + 1, &m, 59))) return 0;
        if (*s == ':' && !(s = p_num(s + 1, &sec, 59))) return 0;
    }
    *out = (h * 3600 + m * 60 + sec) * (neg ? -1 : 1);
    return s;
}

static const char *p_rule(const char *s, struct tzrule *r)
{
    long a, b, c;
    r->time = 7200;
    if (*s == 'M') {
        if (!(s = p_num(s + 1, &a, 12)) || a < 1 || *s != '.') return 0;
        if (!(s = p_num(s + 1, &b, 5)) || b < 1 || *s != '.') return 0;
        if (!(s = p_num(s + 1, &c, 6))) return 0;
        r->type = 'M'; r->m = (int)a; r->w = (int)b; r->d = (int)c;
    } else if (*s == 'J') {
        if (!(s = p_num(s + 1, &a, 365)) || a < 1) return 0;
        r->type = 'J'; r->n = (int)a;
    } else {
        if (!(s = p_num(s, &a, 365))) return 0;
        r->type = 'D'; r->n = (int)a;
    }
    if (*s == '/' && !(s = p_time(s + 1, &r->time, 167))) return 0;
    return s;
}

int tz_set(const char *spec)
{
    long off;
    char std[16], dst[16];
    struct tzrule st, en;
    const char *s = spec;
    int has_dst = 0;
    long std_off, dst_off;

    if (!s) return 0;
    while (*s == ' ' || *s == '\t' || *s == ':') s++;  /* ":" iniziale di POSIX */
    if (!(s = p_name(s, std)) || !(s = p_time(s, &off, 24))) return 0;
    std_off = -off;
    dst_off = std_off + 3600;
    dst[0] = 0;
    /* M3.2.0,M11.1.0 */
    st.type = 'M'; st.m = 3;  st.w = 2; st.d = 0; st.time = 7200; st.n = 0;
    en.type = 'M'; en.m = 11; en.w = 1; en.d = 0; en.time = 7200; en.n = 0;
    if (*s && *s != ',') {
        if (!(s = p_name(s, dst))) return 0;
        has_dst = 1;
        if (*s && *s != ',') {
            if (!(s = p_time(s, &off, 24))) return 0;
            dst_off = -off;
        }
    }
    if (*s == ',') {
        if (!has_dst) return 0;
        if (!(s = p_rule(s + 1, &st)) || *s != ',') return 0;
        if (!(s = p_rule(s + 1, &en))) return 0;
    }
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (*s) return 0;

    Z.std_off = std_off; Z.dst_off = dst_off; Z.has_dst = has_dst;
    Z.start = st; Z.end = en;
    for (off = 0; off < 16; off++) Z.std[off] = std[off], Z.dst[off] = dst[off];
    return 1;
}

void tz_set_fixed(long west_secs)
{
    Z.std_off = -west_secs;
    Z.dst_off = Z.std_off;
    Z.has_dst = 0;
    Z.std[0] = 'G'; Z.std[1] = 'M'; Z.std[2] = 'T'; Z.std[3] = 0;
    Z.dst[0] = 0;
}

/* --------------------------------------------------------------- log */

struct out { char *p; int left; };

static void o_ch(struct out *o, char c) { if (o->left > 1) *o->p++ = c, o->left--; }
static void o_str(struct out *o, const char *s) { while (*s) o_ch(o, *s++); }
static void o_num(struct out *o, long n)
{
    char t[12];
    int i = 0;
    if (n < 0) o_ch(o, '-'), n = -n;
    do t[i++] = (char)('0' + n % 10); while ((n /= 10) && i < 11);
    while (i) o_ch(o, t[--i]);
}
static void o_name(struct out *o, const char *s)
{
    const char *q = s;
    int plain = 1;
    for (; *q; q++) if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z'))) plain = 0;
    if (!plain) o_ch(o, '<');
    o_str(o, s);
    if (!plain) o_ch(o, '>');
}
static void o_time(struct out *o, long secs)
{
    if (secs < 0) o_ch(o, '-'), secs = -secs;
    o_num(o, secs / 3600);
    if (secs % 3600) {
        o_ch(o, ':');
        if ((secs / 60) % 60 < 10) o_ch(o, '0');
        o_num(o, (secs / 60) % 60);
        if (secs % 60) {
            o_ch(o, ':');
            if (secs % 60 < 10) o_ch(o, '0');
            o_num(o, secs % 60);
        }
    }
}
static void o_rule(struct out *o, const struct tzrule *r)
{
    o_ch(o, ',');
    if (r->type == 'M') {
        o_ch(o, 'M'); o_num(o, r->m); o_ch(o, '.'); o_num(o, r->w);
        o_ch(o, '.'); o_num(o, r->d);
    } else {
        if (r->type == 'J') o_ch(o, 'J');
        o_num(o, r->n);
    }
    o_ch(o, '/');
    o_time(o, r->time);
}

void tz_describe(char *buf, int size)
{
    struct out o;
    o.p = buf; o.left = size;
    if (size <= 0) return;
    o_name(&o, Z.std[0] ? Z.std : "UTC");
    o_time(&o, -Z.std_off);
    if (Z.has_dst) {
        o_name(&o, Z.dst);
        if (Z.dst_off != Z.std_off + 3600) o_time(&o, -Z.dst_off);
        o_rule(&o, &Z.start);
        o_rule(&o, &Z.end);
    }
    *o.p = 0;
}
