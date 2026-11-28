/*
 * bigtest-mos -- prova dei pacchetti a 64 bit di MorphOS su nfs-handler
 *
 *   bigtest-mos FILE/A,WFILE/K
 *
 * FILE: file grande (es. NAS:big/grande.bin, 5 GB sparso con marcatori
 *       "NGNFS@<offset>" a offset noti). Prova Examine64
 *       (ACTION_EXAMINE_OBJECT64), ExNext64 sulla cartella, ExamineFH64,
 *       Seek64 e letture oltre i 2 e 4 GB, i rifiuti di Seek a 32 bit.
 * WFILE: file da creare per provare SetFileSize64 (3 GB sparso), poi
 *        cancellato.
 *
 * Solo MorphOS (dos.library 51+). I numeri a 64 bit si stampano con
 * u64str(): niente %lld nella printf di libnix.
 * NG-nfs-handler -- LGPL-2.1
 */
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <string.h>
#include <stdio.h>

static const char verstag[] __attribute__((used)) = "$VER: bigtest-mos 0.1 (28.11.2026)";

static int fails;

static void ok(BOOL cond, const char *what)
{
    printf("%s %s\n", cond ? "OK  " : "FAIL", what);
    if (!cond) fails++;
}

/* decimale di un 64 bit, con zeri a sinistra fino a width */
static const char *u64str(char *buf, QUAD v, int width)
{
    char tmp[24];
    int n = 0, i = 0;
    UQUAD u = v < 0 ? (UQUAD)-v : (UQUAD)v;
    do { tmp[n++] = '0' + (int)(u % 10); u /= 10; } while (u);
    while (n < width) tmp[n++] = '0';
    if (v < 0) buf[i++] = '-';
    while (n) buf[i++] = tmp[--n];
    buf[i] = 0;
    return buf;
}

static void marker(BPTR fh, QUAD off)
{
    char buf[48], expect[24], a[24], b[24];
    LONG n;
    QUAD old = Seek64(fh, off, OFFSET_BEGINNING);
    QUAD now = Seek64(fh, 0, OFFSET_CURRENT);
    printf("     Seek64(%s) = %s, posizione = %s\n", u64str(a, off, 0),
           old < 0 ? "-1" : "ok", u64str(b, now, 0));
    memset(buf, 0, sizeof(buf));
    n = Read(fh, buf, 40);
    buf[n > 0 ? n : 0] = 0;
    printf("     Read = %ld: \"%s\"\n", (long)n, buf);
    strcpy(expect, "NGNFS@");
    u64str(expect + 6, off, 10);
    ok(old >= 0 && now == off && n > 0 && !strncmp(buf, expect, strlen(expect)), expect);
}

int main(void)
{
    LONG args[2] = { 0, 0 };
    struct RDArgs *rda = ReadArgs("FILE/A,WFILE/K", args, NULL);
    const char *file, *wfile, *name;
    struct FileInfoBlock *fib;
    BPTR lock, dir, fh;
    QUAD size = 0;
    char a[24];

    if (!rda) { PrintFault(IoErr(), "bigtest-mos"); return RETURN_FAIL; }
    file  = (const char *)args[0];
    wfile = (const char *)args[1];
    fib = AllocDosObject(DOS_FIB, NULL);
    if (!fib) { FreeArgs(rda); return RETURN_FAIL; }

    printf("== Examine64 per lock (ACTION_EXAMINE_OBJECT64)\n");
    lock = Lock(file, SHARED_LOCK);
    if (!lock) { PrintFault(IoErr(), file); FreeArgs(rda); return RETURN_FAIL; }
    if (Examine64(lock, fib, NULL)) {
        size = fib->fib_Size64;
        printf("     fib_Size = %ld, fib_Size64 = %s\n", (long)fib->fib_Size, u64str(a, size, 0));
        ok(size > 0x100000000LL, "fib_Size64 oltre i 4 GB");
        ok(fib->fib_Size == 0, "fib_Size = 0 oltre i 2 GB");
    } else ok(FALSE, "Examine64");

    printf("== Examine a 32 bit dello stesso file\n");
    if (Examine(lock, fib)) {
        printf("     fib_Size = %ld\n", (long)fib->fib_Size);
        ok(fib->fib_Size == 0, "Examine: fib_Size = 0 oltre i 2 GB");
    } else ok(FALSE, "Examine");

    printf("== ExNext64 nella cartella (ACTION_EXAMINE_NEXT64)\n");
    name = FilePart((STRPTR)file);
    dir = ParentDir(lock);
    if (dir && Examine64(dir, fib, NULL)) {
        BOOL found = FALSE;
        while (ExNext64(dir, fib, NULL)) {
            if (!stricmp(fib->fib_FileName, name)) {
                found = TRUE;
                printf("     %s: fib_Size64 = %s\n", fib->fib_FileName, u64str(a, fib->fib_Size64, 0));
                ok(fib->fib_Size64 == (UQUAD)size, "ExNext64: stessa dimensione di Examine64");
            }
        }
        ok(found, "file trovato con ExNext64");
    } else ok(FALSE, "ParentDir/Examine64 della cartella");
    if (dir) UnLock(dir);
    UnLock(lock);

    fh = Open(file, MODE_OLDFILE);
    if (!fh) { PrintFault(IoErr(), file); FreeArgs(rda); return RETURN_FAIL; }

    printf("== ExamineFH64 (ACTION_EXAMINE_FH64)\n");
    if (ExamineFH64(fh, fib, NULL)) {
        printf("     fib_Size64 = %s\n", u64str(a, fib->fib_Size64, 0));
        ok(fib->fib_Size64 == (UQUAD)size, "ExamineFH64: stessa dimensione");
    } else ok(FALSE, "ExamineFH64");

    printf("== Letture ai marcatori (ACTION_SEEK64)\n");
    marker(fh, 0);
    marker(fh, 2147483640LL);
    marker(fh, 4294967290LL);
    marker(fh, 5368709097LL);
    printf("== Seek a 32 bit oltre i 2 GB (deve fallire)\n");
    ok(Seek(fh, 0, OFFSET_CURRENT) == -1, "Seek a 32 bit rifiutato dopo i 2 GB");
    printf("== Seek64 oltre la fine (deve fallire)\n");
    ok(Seek64(fh, size + 10, OFFSET_BEGINNING) == -1, "Seek64 oltre EOF rifiutato");
    Close(fh);

    if (wfile) {
        printf("== SetFileSize64 a 3 GB (ACTION_SET_FILE_SIZE64)\n");
        fh = Open(wfile, MODE_NEWFILE);
        if (fh) {
            QUAD want = 3LL * 1024 * 1024 * 1024;
            QUAD r = SetFileSize64(fh, want, OFFSET_BEGINNING);
            QUAD got = ExamineFH64(fh, fib, NULL) ? (QUAD)fib->fib_Size64 : -1;
            printf("     SetFileSize64 = %s, fib_Size64 = %s\n", u64str(a, r, 0), u64str(a + 12, got, 0));
            ok(r == want && got == want, "file portato a 3 GB");
            ok(SetFileSize(fh, 100, OFFSET_BEGINNING) == -1,
               "SetFileSize a 32 bit rifiutato su un file oltre i 2 GB");
            Close(fh);
            ok(DeleteFile(wfile), "file di prova cancellato");
        } else ok(FALSE, "apertura WFILE");
    }

    printf("== %s (%d errori)\n", fails ? "FALLITO" : "TUTTO OK", fails);
    FreeDosObject(DOS_FIB, fib);
    FreeArgs(rda);
    return fails ? RETURN_WARN : RETURN_OK;
}
