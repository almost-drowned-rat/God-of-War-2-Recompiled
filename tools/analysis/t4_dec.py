"""PSMT4 texture from a GS memory dump with its 16-colour CT32 CLUT (CSM1, 8x2).
usage: t4_dec.py gsmem.bin tbp_hex tbw w h cbp_hex out.png [alpha_only]"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'engine', 'tools'))
from gsmem import address, save_rgba

BLOCK4 = [[0, 2, 8, 10], [1, 3, 9, 11], [4, 6, 12, 14], [5, 7, 13, 15],
          [16, 18, 24, 26], [17, 19, 25, 27], [20, 22, 28, 30], [21, 23, 29, 31]]
_C = [[0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110],
      [16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126],
      [65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47],
      [81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63],
      [192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174],
      [208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190],
      [129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239],
      [145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255]]
COLUMN4 = _C + [[v + 256 for v in row] for row in _C]


def nib(mem, tbp, tbw, x, y):
    block = tbp + 32 * ((y // 128) * max(tbw // 2, 1) + x // 128) + BLOCK4[(y % 128) // 16][(x % 128) // 32]
    n = COLUMN4[y % 16][x % 32]
    b = mem[(block * 256 + n // 2) & 0x3FFFFF]
    return (b >> 4) if n & 1 else (b & 15)


def main():
    mem = open(sys.argv[1], 'rb').read()
    tbp, tbw, w, h, cbp = int(sys.argv[2], 16), int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), int(sys.argv[6], 16)
    clut = []
    for i in range(16):
        a = address(cbp, 1, i % 8, i // 8, 0x00)
        clut.append((mem[a], mem[a + 1], mem[a + 2], min(255, mem[a + 3] * 2)))
    alpha = len(sys.argv) > 8
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            c = clut[nib(mem, tbp, tbw, x, y)]
            row.append((c[3], c[3], c[3], 255) if alpha else c)
        rows.append(row)
    save_rgba(rows, sys.argv[7])
    print('clut', clut)


main()
