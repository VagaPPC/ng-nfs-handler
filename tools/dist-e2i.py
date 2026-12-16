#!/usr/bin/env python3
"""dist-e2i.py -- copia per Easy2Install del cassetto di distribuzione.

Easy2Install riconosce un programma installato cercando nella destinazione
un file con il nome dell'archivio (L:nfs-handler) e ne legge il $VER. Su
Aminet il nome nfs-handler e' gia' preso, quindi li' l'archivio resta
NG-nfs-handler.lha; per Easy2Install si fa una copia con cassetto
nfs-handler/ e script Install-nfs-handler (stesso contenuto).

uso: dist-e2i.py <cassetto NG-nfs-handler> <cassetto nfs-handler da creare>
"""
import os, shutil, struct, sys

src, dst = sys.argv[1], sys.argv[2]
OLD, NEW = "Install-NG-nfs-handler", "Install-nfs-handler"

if os.path.exists(dst):
    shutil.rmtree(dst)
shutil.copytree(src, dst)

# script: nome e riga $VER
os.remove(os.path.join(dst, OLD))
s = open(os.path.join(src, OLD), encoding="latin-1").read()
assert s.count("$VER: " + OLD) == 1
open(os.path.join(dst, NEW), "w", encoding="latin-1").write(
    s.replace("$VER: " + OLD, "$VER: " + NEW))

# icona: tooltype SCRIPT= (stringa preceduta dalla sua lunghezza, 32 bit)
os.remove(os.path.join(dst, OLD + ".info"))
d = open(os.path.join(src, OLD + ".info"), "rb").read()
old, new = ("SCRIPT=" + OLD + "\0").encode(), ("SCRIPT=" + NEW + "\0").encode()
i = d.find(old)
assert i >= 4 and d.count(old) == 1 and struct.unpack(">I", d[i-4:i])[0] == len(old)
d = d[:i-4] + struct.pack(">I", len(new)) + new + d[i+len(old):]
open(os.path.join(dst, NEW + ".info"), "wb").write(d)
