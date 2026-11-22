#!/usr/bin/env python3
# sc2shot.py - render an MSX VRAM dump in SCREEN 2 (Graphics II) as a PNG.
#
#   python sc2shot.py vram.bin state.txt out.png [--scale 2]
#
# It reads the tables where the VDP registers in state.txt (openmsx.tcl's
# dump) say they are, through the name table, so it shows what the TMS9918
# would -- not what the renderer meant to write. The palette is png2sc2.py's.
import sys
from PIL import Image

TMS = [(0, 0, 0), (0, 0, 0), (33, 200, 66), (94, 220, 120), (84, 85, 237),
       (125, 118, 252), (212, 82, 77), (66, 235, 245), (252, 85, 84),
       (255, 121, 120), (212, 193, 84), (230, 206, 128), (33, 176, 59),
       (201, 91, 186), (204, 204, 204), (255, 255, 255)]


def main():
    vram = open(sys.argv[1], 'rb').read()
    regs = {}
    for line in open(sys.argv[2]):
        k, _, v = line.strip().partition('=')
        if k.startswith('vdp'):
            regs[int(k[3:])] = int(v, 16)
    scale = int(sys.argv[sys.argv.index('--scale') + 1]) if '--scale' in sys.argv else 2
    if not (regs.get(0, 0) & 2):
        print('sc2shot: R0=%02X is not Graphics II' % regs.get(0, 0))
    name = (regs[2] & 0x0F) << 10
    col = (regs[3] & 0x80) << 6          # Graphics II: bit 7 picks 0x0000/0x2000
    pat = (regs[4] & 0x04) << 11         # bit 2 picks 0x0000/0x2000
    back = TMS[regs[7] & 15]
    blank = not (regs[1] & 0x40)
    img = Image.new('RGB', (256, 192), back)
    px = img.load()
    if not blank:
        for cy in range(24):
            third = (cy >> 3) * 2048
            for cx in range(32):
                n = vram[name + cy * 32 + cx]
                for r in range(8):
                    p = vram[pat + third + n * 8 + r]
                    c = vram[col + third + n * 8 + r]
                    fg, bg = TMS[c >> 4] if c >> 4 else back, TMS[c & 15] if c & 15 else back
                    for b in range(8):
                        px[cx * 8 + b, cy * 8 + r] = fg if p & (0x80 >> b) else bg
    img = img.resize((256 * scale, 192 * scale), Image.NEAREST)
    img.save(sys.argv[3])
    print('sc2shot: %s%s' % (sys.argv[3], ' (display blanked)' if blank else ''))


if __name__ == '__main__':
    main()
