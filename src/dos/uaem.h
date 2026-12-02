/*
 * Metadati Amiga in file accessori, compatibili con gli emulatori:
 *
 *  - "nome.uaem" (FS-UAE, WinUAE, Amiberry): una riga di testo
 *      hsparwed AAAA-MM-GG hh:mm:ss.cc [commento]
 *    lettera presente = bit attivo; per R, W, E, D = permesso CONCESSO
 *    (al contrario dei bit Amiga). Data = ora Amiga cosi' com'e' (nessun
 *    fuso). Commento in ASCII, gli altri caratteri come %xx.
 *  - "_UAEFSDB.___" (UAE/E-UAE su Unix): un file per cartella, record da
 *    600 byte: valido(1) modo(4, big-endian, bit Amiga) nome Amiga(257)
 *    nome nativo(257) commento(81, Latin-1).
 *
 * Niente libc: compilato nell'handler e sull'host (tools/uaemtest).
 */
#ifndef NFS_UAEM_H
#define NFS_UAEM_H

#define AM_PROT     1
#define AM_DATE     2
#define AM_COMMENT  4

struct AMeta {
    unsigned char has;          /* AM_* presenti */
    long  prot;                 /* bit FIBF Amiga (RWED attivi = negati) */
    long  days, mins, ticks;    /* DateStamp, ora locale */
    char  comment[80];          /* Latin-1, max 79 caratteri */
};

#define FSDB_NAME     "_UAEFSDB.___"
#define FSDB_RECSIZE  600

/* Contenuto di un .uaem -> m. 1 se valido. */
int uaem_parse(const char *buf, long len, struct AMeta *m);

/* Record valido per il nome nativo nname nel contenuto di _UAEFSDB.___
 * -> m (permessi e commento). 1 se trovato. */
int fsdb_find(const unsigned char *buf, long len, const char *nname, struct AMeta *m);

/* --- scrittura --- */

/* Riga .uaem (con "\n" finale, come Amiberry) in out; ritorna la lunghezza.
 * Commento: ASCII, i caratteri <32, >127, % \\ * ? " / | < > e un punto o
 * spazio finale come %xx (come aname_to_nname di Amiberry). size >= 256. */
int uaem_format(char *out, int size, const struct AMeta *m);

/* Record di _UAEFSDB.___ (FSDB_RECSIZE byte). */
void fsdb_record(unsigned char *rec, int valid, long prot, const char *aname,
                 const char *nname, const char *comment);

/* Posizione del record per nname (valid_only: solo record validi), -1 se
 * non c'e'. */
long fsdb_find_off(const unsigned char *buf, long len, const char *nname, int valid_only);

/* Numero di record validi. */
int fsdb_count_valid(const unsigned char *buf, long len);

/* 1 se servono file accessori: commento, bit HSPA, oppure RWED diversi da
 * ----rwed e (solo file) ----r-e- (regola di Amiberry piu' HSPA). */
int meta_needed(const struct AMeta *m, int isdir);

/* 1 se name e' un file accessorio da nascondere: *.uaem, *.uaem.tmp
 * (senza maiuscole/minuscole) o _UAEFSDB.___ */
int meta_is_sidecar(const char *name);

/* Se name finisce in ".uaem" (esatto, come lo scrivono gli emulatori),
 * lunghezza del nome del file a cui appartiene, altrimenti -1. */
int uaem_base_len(const char *name);

#endif
