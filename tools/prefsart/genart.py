#!/usr/bin/env python3
"""Genera src/prefs/about_art.h: le immagini della finestra About di NFSPrefs.

  python3 tools/prefsart/genart.py LOGO.iff > src/prefs/about_art.h

- palla Boing statica, 2 piani (0 trasparente, 1 rosso, 2 bianco, 3 ombra),
  calcolata qui: a scacchi, inclinata come la demo originale;
- logo VagaPPC: il BODY e la CMAP di un ILBM (quello di VFM, icons/vagappc.iff),
  copiati tali e quali (ByteRun1).
MUI (classe Bodychunk, gia' in MUI 3.8) adatta i colori a quelli dello schermo:
su un Workbench a pochi colori la palla diventa nero/bianco/grigio.
Il file generato e' nel repository: sull'Amiga non serve Python.
"""
import math
import struct
import sys

BALL = 64                       # lato della palla in pixel (pari)
BALL_COLORS = [(0x9b, 0x30, 0xc8),   # 0 trasparente (viola della griglia)
               (0xdd, 0x22, 0x22),   # 1 rosso
               (0xff, 0xff, 0xff),   # 2 bianco
               (0x55, 0x55, 0x66)]   # 3 ombra sul bordo


def ball_pixels():
    r = BALL / 2.0 - 0.5
    tilt = math.radians(-17)            # asse inclinato come la Boing
    spin = math.radians(12)
    seg = math.pi / 8                   # 16 spicchi, 8 fasce
    px = []
    for y in range(BALL):
        row = []
        for x in range(BALL):
            dx, dy = (x - r) / r, (y - r) / r
            d2 = dx * dx + dy * dy
            if d2 > 1.0:
                row.append(0)
                continue
            dz = math.sqrt(1.0 - d2)
            # rotazione sull'asse z (inclinazione)
            rx = dx * math.cos(tilt) - dy * math.sin(tilt)
            ry = dx * math.sin(tilt) + dy * math.cos(tilt)
            lat = math.asin(max(-1.0, min(1.0, ry)))
            lon = math.atan2(rx, dz) + spin
            c = (int(math.floor(lon / seg)) + int(math.floor((lat + math.pi / 2) / seg))) & 1
            # bordo in ombra a destra in basso, come la luce dell'originale
            if d2 > 0.86 and dx + dy > 0.35:
                row.append(3)
            else:
                row.append(1 if c else 2)
        px.append(row)
    return px


def planar(px, depth):
    """BODY ILBM non compresso: per ogni riga, un piano dopo l'altro."""
    w = len(px[0])
    bpr = ((w + 15) // 16) * 2
    out = bytearray()
    for row in px:
        for p in range(depth):
            line = bytearray(bpr)
            for x, v in enumerate(row):
                if v >> p & 1:
                    line[x >> 3] |= 0x80 >> (x & 7)
            out += line
    return bytes(out)


def read_ilbm(path):
    d = open(path, "rb").read()
    if d[:4] != b"FORM" or d[8:12] != b"ILBM":
        sys.exit("%s: non e' un ILBM" % path)
    i, ck = 12, {}
    while i + 8 <= len(d):
        name = d[i:i + 4]
        n = struct.unpack(">I", d[i + 4:i + 8])[0]
        ck[name] = d[i + 8:i + 8 + n]
        i += 8 + n + (n & 1)
    w, h = struct.unpack(">HH", ck[b"BMHD"][0:4])
    depth, masking, comp = ck[b"BMHD"][8], ck[b"BMHD"][9], ck[b"BMHD"][10]
    cmap = ck[b"CMAP"]
    cols = [tuple(cmap[j:j + 3]) for j in range(0, len(cmap) - 2, 3)]
    return w, h, depth, masking, comp, cols, ck[b"BODY"]


def c_bytes(name, data):
    s = ["static const UBYTE %s[%d] = {" % (name, len(data))]
    for j in range(0, len(data), 16):
        s.append("    " + ",".join("0x%02x" % b for b in data[j:j + 16]) + ",")
    s.append("};")
    return "\n".join(s)


def c_colors(name, cols):
    s = ["static const ULONG %s[%d] = {" % (name, len(cols) * 3)]
    for r, g, b in cols:
        s.append("    0x%08x,0x%08x,0x%08x," % (r * 0x01010101, g * 0x01010101, b * 0x01010101))
    s.append("};")
    return "\n".join(s)


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 1
    w, h, depth, masking, comp, cols, body = read_ilbm(argv[1])
    print("/* Generato da tools/prefsart/genart.py: non modificare a mano */")
    print("#define BALL_W %d\n#define BALL_H %d\n#define BALL_DEPTH 2" % (BALL, BALL))
    print(c_colors("ball_colors", BALL_COLORS))
    print(c_bytes("ball_body", planar(ball_pixels(), 2)))
    print("#define LOGO_W %d\n#define LOGO_H %d\n#define LOGO_DEPTH %d" % (w, h, depth))
    print("#define LOGO_COMPRESSION %d\n#define LOGO_MASKING %d" % (comp, masking))
    print(c_colors("logo_colors", cols[:1 << depth]))
    print(c_bytes("logo_body", body))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
