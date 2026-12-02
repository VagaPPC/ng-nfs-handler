#!/usr/bin/env python3
"""Prepara sul server NFS una cartella di prova per i metadati Amiga.

  python3 prepara_uaem.py /exp/amigatest

Crea /exp/amigatest/uaem (la ricrea se c'e' gia') con file .uaem
(formato Amiberry/FS-UAE) e un _UAEFSDB.___ (formato E-UAE). Tutti i file
hanno data NFS 1-1-2024 12:00 UTC: se l'Amiga mostra un'altra data, viene
dal .uaem. Il risultato atteso e' in fondo (e stampato alla fine).
"""
import os
import shutil
import struct
import sys

ATTESO = """\
List <volume>:uaem      (con l'opzione UAEMETA attiva, predefinita)
  a.txt        hspa-w-d  01-Mag-20 10:30:00   : commento di prova
  b.txt        ----r-e-  24-Dic-19 18:00:00   (nessun commento)
  c.txt        ----rwed  15-Lug-26 14:00:00   : percento % accento a-grave
  d.txt        ----rw-d  data NFS (.uaem non valido, nel log "non valido")
  cartella     ---arwed  01-Gen-21 00:00:00   : una cartella   (Dir)
  fsdb         Dir
  solo_accessori Dir   (vuota per l'Amiga)
  e NIENTE file .uaem, .uaem.tmp, _UAEFSDB.___ nell'elenco
List <volume>:uaem/fsdb
  e1.txt       -s--rwe-  data NFS             : nota E-UAE
  e2.txt       ----rw-d  data NFS (record non valido: ignorato)
  e3.txt       ----r-e-  02-Feb-22 02:02:02   : vince il .uaem
List <volume>:uaem/rev   (prove della revisione, vedi revisione.amiga)
  rotto.txt    ----rw-d  data NFS (.uaem non valido)
  bloccato     Dir  (_UAEFSDB.___ illeggibile: chmod 000)
  par          Dir  (p1..p8 per le scritture in parallelo)
List <volume>:uaem/del   (cancellazione in blocco, vedi cancella.amiga)
  f01..f30     file senza metadati
  m.txt        ----rwed  15-Lug-26 14:00:00   : con .uaem
  e.txt        -s--rwed  data NFS             : con record E-UAE
  sotto        Dir con s1..s5
"""

T = 1704110400  # 2024-01-01 12:00:00 UTC


def rec(valid, mode, aname, nname, comment):
    def fld(s, n):
        b = s.encode("latin-1") if isinstance(s, str) else s
        return b[:n - 1].ljust(n, b"\0")
    r = struct.pack(">BI", valid, mode) + fld(aname, 257) + fld(nname, 257) + fld(comment, 81)
    assert len(r) == 600
    return r


def put(path, data=b""):
    with open(path, "wb") as f:
        f.write(data)


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 1
    base = os.path.join(argv[1], "uaem")
    if os.path.exists(base):
        shutil.rmtree(base)
    os.makedirs(os.path.join(base, "fsdb"))
    os.makedirs(os.path.join(base, "cartella"))
    os.makedirs(os.path.join(base, "solo_accessori"))
    put(os.path.join(base, "solo_accessori", "fantasma.uaem"), b"----rwed 2021-01-01 00:00:00.00\n")
    put(os.path.join(base, "solo_accessori", "_UAEFSDB.___"), rec(1, 0, "x", "x", "x"))

    for n in ("a.txt", "b.txt", "c.txt", "d.txt"):
        put(os.path.join(base, n), b"prova\n")
    put(os.path.join(base, "a.txt.uaem"), b"hspa-w-d 2020-05-01 10:30:00.00 commento di prova\n")
    put(os.path.join(base, "b.txt.uaem"), b"----r-e- 2019-12-24 18:00:00.00\n")
    put(os.path.join(base, "c.txt.uaem"), b"----rwed 2026-07-15 14:00:00.00 percento %25 accento %e0\n")
    put(os.path.join(base, "d.txt.uaem"), b"spazzatura\n")
    put(os.path.join(base, "cartella.uaem"), b"---arwed 2021-01-01 00:00:00.00 una cartella\n")
    put(os.path.join(base, "orfano.txt.uaem"), b"----rwed 2021-01-01 00:00:00.00 senza file\n")
    put(os.path.join(base, "nascosto.uaem.tmp"), b"x")

    fs = os.path.join(base, "fsdb")
    for n in ("e1.txt", "e2.txt", "e3.txt"):
        put(os.path.join(fs, n), b"prova\n")
    # E-UAE: bit Amiga cosi' come sono (RWED attivo = negato)
    put(os.path.join(fs, "_UAEFSDB.___"),
        rec(1, 0x40 | 0x01, "e1.txt", "e1.txt", "nota E-UAE") +
        rec(0, 0xff, "e2.txt", "e2.txt", "record cancellato") +
        rec(1, 0x00, "e3.txt", "e3.txt", "perde"))
    put(os.path.join(fs, "e3.txt.uaem"), b"----r-e- 2022-02-02 02:02:02.00 vince il .uaem\n")

    # revisione: .uaem non valido, _UAEFSDB.___ illeggibile, scritture parallele
    rev = os.path.join(base, "rev")
    os.makedirs(os.path.join(rev, "bloccato"))
    os.makedirs(os.path.join(rev, "par"))
    put(os.path.join(rev, "rotto.txt"), b"prova\n")
    put(os.path.join(rev, "rotto.txt.uaem"), b"spazzatura\n")
    put(os.path.join(rev, "bloccato", "f.txt"), b"prova\n")
    put(os.path.join(rev, "bloccato", "_UAEFSDB.___"), rec(1, 0x40, "altro", "altro", "da non toccare"))
    for i in range(1, 9):
        put(os.path.join(rev, "par", "p%d" % i), b"prova\n")

    # cancellazione in blocco: file senza metadati e due con metadati
    dl = os.path.join(base, "del")
    os.makedirs(os.path.join(dl, "sotto"))
    for i in range(1, 31):
        put(os.path.join(dl, "f%02d" % i), b"prova\n")
    for i in range(1, 6):
        put(os.path.join(dl, "sotto", "s%d" % i), b"prova\n")
    put(os.path.join(dl, "m.txt"), b"prova\n")
    put(os.path.join(dl, "m.txt.uaem"), b"----rwed 2026-07-15 14:00:00.00 con .uaem\n")
    put(os.path.join(dl, "e.txt"), b"prova\n")
    put(os.path.join(dl, "_UAEFSDB.___"), rec(1, 0x40, "e.txt", "e.txt", "con record E-UAE"))

    for root, dirs, files in os.walk(base):
        for n in files + dirs:
            os.utime(os.path.join(root, n), (T, T))
    os.chmod(os.path.join(rev, "bloccato", "_UAEFSDB.___"), 0)
    print("Creata", base)
    print(ATTESO)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
