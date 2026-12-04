#!/usr/bin/env python3
"""Prepara sul server NFS i dati per misurare la velocita' (bench.amiga).

  python3 prepara_bench.py /exp/amigatest

Crea /exp/amigatest/bench (lo ricrea se c'e' gia'), senza file di
metadati, per misurare quanto costano i metadati anche dove non ci sono:
  bench/molti    200 file da 1 KB con la loro icona .info (un cassetto
                 pieno, come lo apre il Workbench)
  bench/albero   4 cartelle con 50 file da 2 KB ciascuna (copia di molti
                 file piccoli)
Va rilanciato prima di ogni giro di bench.amiga (toglie bench/copia).
"""
import os
import shutil
import sys

T = 1704110400  # 2024-01-01 12:00:00 UTC


def put(path, data):
    with open(path, "wb") as f:
        f.write(data)


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 1
    base = os.path.join(argv[1], "bench")
    if os.path.exists(base):
        shutil.rmtree(base)
    os.makedirs(os.path.join(base, "molti"))
    # icona .info qualsiasi: per il Workbench conta che ci sia un file
    icon = b"\xe3\x10\x00\x01" + b"\0" * 1020
    for i in range(1, 201):
        put(os.path.join(base, "molti", "file%03d" % i), b"x" * 1024)
        put(os.path.join(base, "molti", "file%03d.info" % i), icon)
    for d in range(1, 5):
        sub = os.path.join(base, "albero", "dir%d" % d)
        os.makedirs(sub)
        for i in range(1, 51):
            put(os.path.join(sub, "f%02d.txt" % i), b"y" * 2048)
    for root, dirs, files in os.walk(base):
        for n in files + dirs:
            os.utime(os.path.join(root, n), (T, T))
    print("Creata", base, "(200 file + 200 icone in molti, 200 file in albero)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
