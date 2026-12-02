#!/usr/bin/env python3
"""Mostra i metadati Amiga scritti in una cartella (e sottocartelle).

  python3 mostra_uaem.py /exp/amigatest/uaem > uaem.txt

Per ogni .uaem stampa la riga; per ogni _UAEFSDB.___ i record (V = valido,
- = annullato) con permessi Amiga, nomi e commento; per ogni file la data
NFS in UTC.
"""
import datetime
import os
import struct
import sys


def prot(m):
    s = ""
    for i, c in enumerate("hsparwed"):
        bit = (m >> (7 - i)) & 1
        if i >= 4:
            bit = not bit
        s += c if bit else "-"
    return s


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 1
    for root, dirs, files in sorted(os.walk(argv[1])):
        dirs.sort()
        print("==", root)
        for n in sorted(files + dirs):
            p = os.path.join(root, n)
            st = os.lstat(p)
            t = datetime.datetime.fromtimestamp(st.st_mtime, datetime.timezone.utc)
            kind = "dir " if os.path.isdir(p) else "file"
            line = "  %s %-24s %s UTC  %o" % (kind, n, t.strftime("%Y-%m-%d %H:%M:%S"), st.st_mode & 0o777)
            if n.endswith(".uaem") and not os.path.isdir(p):
                with open(p, "rb") as f:
                    line += "\n      | " + f.read().decode("latin-1").rstrip("\n")
            if n == "_UAEFSDB.___":
                try:
                    with open(p, "rb") as f:
                        data = f.read()
                except PermissionError:
                    data = b""
                    line += "\n      | (illeggibile)"
                for off in range(0, len(data) - 599, 600):
                    r = data[off:off + 600]
                    v, m = struct.unpack(">BI", r[:5])
                    an = r[5:262].split(b"\0")[0].decode("latin-1")
                    nn = r[262:519].split(b"\0")[0].decode("utf-8", "replace")
                    cm = r[519:600].split(b"\0")[0].decode("latin-1")
                    line += "\n      | %s %08x %s a=%r n=%r c=%r" % ("V" if v else "-", m, prot(m & 0xff), an, nn, cm)
                if len(data) % 600:
                    line += "\n      | (%d byte in piu' in fondo)" % (len(data) % 600)
            print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
