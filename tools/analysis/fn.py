"""Disassemble the function that contains an address (from build/functions.json), with call targets named from
config/names.csv. usage: python -I fn.py ADDR [--callers]   (-I so tools/analysis/dis.py does not shadow dis)"""
import bisect, csv, json, os, struct, sys
import capstone

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "games", "gow2")
elf = open(ROOT + r"\extracted\SCES_542.06", "rb").read()
fj = json.load(open(ROOT + r"\build\functions.json"))
F = sorted(fj["functions"], key=lambda f: f["addr"])
A = [f["addr"] for f in F]
names = {}
for row in csv.DictReader(open(ROOT + r"\config\names.csv", encoding="utf-8")):
    try:
        names[int(row.get("address") or row.get("addr"), 16)] = row.get("name", "")
    except (TypeError, ValueError):
        pass


def containing(a):
    i = bisect.bisect_right(A, a) - 1
    return F[i] if i >= 0 else None


def read(va, n):
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phnum, = struct.unpack_from("<H", elf, 0x2C)
    for i in range(phnum):
        t, off, v, pa, fsz, msz = struct.unpack_from("<6I", elf, phoff + i * 32)
        if t == 1 and v <= va < v + fsz:
            return elf[off + va - v: off + va - v + n]
    return b""


def main():
    a = int(sys.argv[1], 16)
    f = containing(a)
    print("function 0x%08X-0x%08X %s" % (f["addr"], f["end"], names.get(f["addr"], "")))
    if "--callers" in sys.argv:
        for c in f.get("callers", []):
            g = containing(c)
            print("  called at 0x%08X in 0x%08X %s" % (c, g["addr"], names.get(g["addr"], "")))
        return
    md = capstone.Cs(capstone.CS_ARCH_MIPS, capstone.CS_MODE_MIPS64 | capstone.CS_MODE_LITTLE_ENDIAN)
    code = read(f["addr"], f["end"] - f["addr"])
    for k in range(0, len(code), 4):
        va = f["addr"] + k
        w, = struct.unpack_from("<I", code, k)
        ins = list(md.disasm(code[k:k + 4], va))
        text = ("%s %s" % (ins[0].mnemonic, ins[0].op_str)) if ins else "?"
        note = ""
        if w >> 26 == 3:
            t = ((va + 4) & 0xF0000000) | ((w & 0x03FFFFFF) << 2)
            note = "  ; -> 0x%08X %s" % (t, names.get(t, ""))
        print("%08X: %08X  %s%s" % (va, w, text, note))


main()
