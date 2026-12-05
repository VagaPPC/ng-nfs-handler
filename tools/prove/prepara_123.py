#!/usr/bin/env python3
"""Prepara sul server NFS i dati per le prove della 1.2.3.

  python3 prepara_123.py /exp/amigatest        prepara ren/ e hard/
  python3 prepara_123.py /exp/amigatest check  controlla i risultati

ren/   rename che cambia solo maiuscole/minuscole:
         fcase.txt         da rinominare FCase.TXT
         casea/dentro.txt  cartella da rinominare CaseA
         due/a, due/A      due file diversi (server Linux: distingue le
                           maiuscole): Rename a A deve essere rifiutato
hard/  HARD=YES: grande (64 MB) da copiare con la rete staccata a meta'
"""
import hashlib
import os
import shutil
import sys

GRANDE = 64 * 1024 * 1024


def put(path, data):
    with open(path, "wb") as f:
        f.write(data)


def sha1(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def prepara(base):
    for d in ("ren", "hard"):
        p = os.path.join(base, d)
        if os.path.exists(p):
            shutil.rmtree(p)
    ren = os.path.join(base, "ren")
    os.makedirs(os.path.join(ren, "casea"))
    os.makedirs(os.path.join(ren, "due"))
    put(os.path.join(ren, "fcase.txt"), b"file da rinominare\n")
    put(os.path.join(ren, "casea", "dentro.txt"), b"dentro la cartella\n")
    put(os.path.join(ren, "due", "a"), b"sono a minuscola\n")
    put(os.path.join(ren, "due", "A"), b"sono A maiuscola\n")
    hard = os.path.join(base, "hard")
    os.makedirs(hard)
    blocco = bytes(range(256)) * 4096          # 1 MB riconoscibile
    with open(os.path.join(hard, "grande"), "wb") as f:
        for i in range(GRANDE // len(blocco)):
            f.write(i.to_bytes(4, "big") + blocco[4:])
    print("Preparati", ren, "e", hard)


def check(base):
    ok = True
    ren = os.path.join(base, "ren")
    nomi = sorted(os.listdir(ren))
    print("ren:", nomi)
    for atteso in ("FCase.TXT", "CaseA"):
        if atteso not in nomi:
            print("  ERRORE: manca", atteso); ok = False
    for vecchio in ("fcase.txt", "casea"):
        if vecchio in nomi:
            print("  ERRORE: c'e' ancora", vecchio); ok = False
    if os.path.exists(os.path.join(ren, "CaseA", "dentro.txt")):
        print("  CaseA/dentro.txt presente")
    else:
        print("  ERRORE: CaseA/dentro.txt mancante"); ok = False
    due = os.path.join(ren, "due")
    for n, t in (("a", b"sono a minuscola\n"), ("A", b"sono A maiuscola\n")):
        p = os.path.join(due, n)
        if not os.path.exists(p) or open(p, "rb").read() != t:
            print("  ERRORE: due/%s cambiato o mancante" % n); ok = False
    print("  due/a e due/A intatti" if ok else "")
    hard = os.path.join(base, "hard")
    g, c = os.path.join(hard, "grande"), os.path.join(hard, "copia")
    if os.path.exists(c):
        same = os.path.getsize(c) == os.path.getsize(g) and sha1(c) == sha1(g)
        print("hard/copia:", "IDENTICA a grande" if same else "DIVERSA da grande!")
        ok = ok and same
    else:
        print("hard/copia: non c'e' (prova HARD non fatta?)")
    print("TUTTO OK" if ok else "CI SONO ERRORI")
    return 0 if ok else 1


def main(argv):
    if len(argv) == 2:
        prepara(argv[1]); return 0
    if len(argv) == 3 and argv[2] == "check":
        return check(argv[1])
    print(__doc__); return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
