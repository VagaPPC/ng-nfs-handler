/*
 * Fuso orario con ora legale per data, da una stringa POSIX TZ
 * (es. "CET-1CEST,M3.5.0,M10.5.0/3"). Nessuna dipendenza dalla libc: si
 * compila anche sull'host per le prove (tools/tztest).
 *
 * Tempi in secondi dal 1970-01-01. "utc" = tempo vero (quello di NFS),
 * "local" = ora dell'orologio Amiga espressa come se fosse UTC.
 */
#ifndef NFS_TZ_H
#define NFS_TZ_H

typedef long long tz_time;

/* Imposta le regole da una stringa POSIX. Ritorna 1 se valida, 0 se no
 * (in quel caso le regole precedenti restano). */
int  tz_set(const char *spec);

/* Fuso fisso, senza ora legale: secondi a OVEST di UTC (loc_GMTOffset*60). */
void tz_set_fixed(long west_secs);

/* Scostamento (secondi a EST di UTC) in vigore all'istante utc:
 * local = utc + tz_offset_utc(utc). */
long tz_offset_utc(tz_time utc);

/* Da ora locale a UTC. L'ora che si ripete in autunno vale come ora
 * legale; quella che manca in primavera da' un risultato vicino. */
tz_time tz_local_to_utc(tz_time local);
static inline tz_time tz_utc_to_local(tz_time utc) { return utc + tz_offset_utc(utc); }

/* Descrizione per il log: "CET-1CEST,M3.5.0/2,M10.5.0/3" normalizzata. */
void tz_describe(char *buf, int size);

#endif
