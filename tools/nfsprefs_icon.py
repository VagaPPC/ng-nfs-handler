#!/usr/bin/env python3
"""Icona di NFSPrefs in stile Prefs di OS3.1 (4 colori, palette standard).

  nfsprefs_icon.py OUT.info [ANTEPRIMA.png]

Disegno: un'unita' disco (volume Amiga) collegata con un cavo a un server
in rete. Icona WBTOOL classica (OS2/OS3: DiskObject + Image planari a 2
bitplane), immagine selezionata disegnata a parte (colori invertiti come
fa il Workbench con le icone di sistema).
"""
import struct
import sys

W, H = 50, 26
# 0 grigio, 1 nero, 2 bianco, 3 blu (palette di Workbench 3.1)
PAL = [(0xAA, 0xAA, 0xAA), (0x00, 0x00, 0x00), (0xFF, 0xFF, 0xFF), (0x66, 0x88, 0xBB)]


def draw():
    img = [[0] * W for _ in range(H)]

    def px(x, y, c):
        if 0 <= x < W and 0 <= y < H:
            img[y][x] = c

    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                px(x, y, c)

    def bevel(x0, y0, x1, y1, fill, raised=True):
        rect(x0, y0, x1, y1, fill)
        hi, lo = (2, 1) if raised else (1, 2)
        for x in range(x0, x1 + 1):
            px(x, y0, hi)
            px(x, y1, lo)
        for y in range(y0, y1 + 1):
            px(x0, y, hi)
            px(x1, y, lo)

    # --- server (a destra): torre grigia con cassetti blu e led
    bevel(33, 1, 47, 24, 0)
    for i, y in enumerate((4, 9, 14)):
        bevel(35, y, 45, y + 3, 3, raised=False)
        px(44, y + 1, 2)                      # led
    rect(36, 20, 44, 20, 1)                   # griglia
    rect(36, 22, 44, 22, 1)

    # --- cavo di rete
    for x in range(26, 33):
        px(x, 16, 1)
    rect(24, 15, 26, 17, 1)                   # spina sul disco
    rect(31, 15, 32, 17, 1)                   # spina sul server

    # --- unita' disco (a sinistra): scatola blu in rilievo con "NFS"
    bevel(1, 9, 24, 23, 3)
    rect(3, 20, 22, 20, 1)                    # fessura
    px(21, 11, 2)
    px(22, 11, 2)                             # led
    font = {
        'N': ["#..#", "##.#", "#.##", "#..#", "#..#"],
        'F': ["####", "#...", "###.", "#...", "#..."],
        'S': [".###", "#...", ".##.", "...#", "###."],
    }
    x = 4
    for ch in "NFS":
        for dy, row in enumerate(font[ch]):
            for dx, c in enumerate(row):
                if c == '#':
                    px(x + dx, 12 + dy, 2)
        x += 5

    # --- foglio "preferenze" sopra il disco: tre cursori
    bevel(3, 1, 22, 7, 0)
    for y, pos in ((3, 8), (5, 15)):
        rect(5, y, 20, y, 1)
        rect(pos, y - 1, pos + 1, y + 1, 3)
    return img


def selected(img):
    """come il Workbench: il grigio diventa blu, il blu grigio"""
    swap = {0: 3, 3: 0, 1: 1, 2: 2}
    return [[swap[c] for c in row] for row in img]


def planar(img):
    words = (W + 15) // 16
    out = bytearray()
    for plane in range(2):
        for row in img:
            bits = [(c >> plane) & 1 for c in row] + [0] * (words * 16 - W)
            for i in range(0, len(bits), 8):
                b = 0
                for bit in bits[i:i + 8]:
                    b = (b << 1) | bit
                out.append(b)
    return bytes(out)


def image_struct(img):
    return struct.pack('>hhhhhIBBI', 0, 0, W, H, 2, 1, 3, 0, 0) + planar(img)


def diskobject():
    gadget = struct.pack('>IhhhhHHHIIIIIhI',
                         0, 0, 0, W, H + 1,
                         0x0006,              # GADGIMAGE | GADGHIMAGE
                         0x0003,              # RELVERIFY | GADGIMMEDIATE
                         0x0001,              # BOOLGADGET
                         1, 1, 0, 0, 0, 0,    # GadgetRender, SelectRender
                         1)                   # UserData: revisione OS2+
    do = struct.pack('>HH', 0xE310, 1) + gadget
    do += struct.pack('>BBIIiiIII',
                      3, 0,                   # WBTOOL
                      0, 0,                   # DefaultTool, ToolTypes
                      -0x80000000, -0x80000000,  # NO_ICON_POSITION
                      0, 0,                   # DrawerData, ToolWindow
                      16384)                  # StackSize
    assert len(do) == 78
    return do


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 1
    img = draw()
    data = diskobject() + image_struct(img) + image_struct(selected(img))
    with open(argv[1], 'wb') as f:
        f.write(data)
    if len(argv) > 2:
        from PIL import Image
        scale = 8
        pv = Image.new('RGB', (W * 2 + 3, H))
        pv.paste((60, 60, 60), (0, 0, W * 2 + 3, H))
        for y in range(H):
            for x in range(W):
                pv.putpixel((x, y), PAL[img[y][x]])
                pv.putpixel((x + W + 3, y), PAL[selected(img)[y][x]])
        # pixel Amiga non quadrati (640x256): alti il doppio
        pv = pv.resize(((W * 2 + 3) * scale, H * scale * 2), Image.NEAREST)
        pv.save(argv[2])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
