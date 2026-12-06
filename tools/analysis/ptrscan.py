"""Static pointer scan (standing rule "run-time code from the disc, by content", the main ELF part): every pointer
into the executable's code - aligned data words outside the code, and lui + addiu/ori pairs inside it - checked
against the translated functions (build/functions.json). A pointer that lands on code no function starts at is a
function the translation may lack (reached only through that pointer), unless it points into a function's body
(a jump-table case, a return address) - those are listed apart.

usage: python -I ptrscan.py            (writes build/ptrscan.txt)"""
import bisect, json, os, struct
from collections import defaultdict

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "games", "gow2")
elf = open(ROOT + r"\extracted\SCES_542.06", "rb").read()
fj = json.load(open(ROOT + r"\build\functions.json"))
F = sorted(fj["functions"], key=lambda f: f["addr"])
starts = [f["addr"] for f in F]
ends = [f["end"] for f in F]
startset = set(starts)

# Sections: code = executable SHF_EXECINSTR sections; data = allocated, non-executable, with file bytes.
shoff, = struct.unpack_from("<I", elf, 0x20)
shentsize, shnum, shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
def sh(i):
    return struct.unpack_from("<10I", elf, shoff + i * shentsize)
strtab = sh(shstrndx)
def secname(off):
    s = elf[strtab[4] + off:]
    return s[:s.index(b"\0")].decode()
code, data = [], []
for i in range(shnum):
    name, typ, flags, addr, off, size = sh(i)[:6]
    if not flags & 2 or not addr or not size:
        continue
    n = secname(name)
    if flags & 4 and n == ".text":
        code.append((addr, addr + size, off, n))
    elif flags & 4:
        # GoW II's .data is flagged executable (it holds the VU microcode, .DVP.ovlytab) - data, not EE code;
        # a pointer into it is a data pointer.
        data.append((addr, addr + size, off, n))
    elif typ != 8:            # not NOBITS
        data.append((addr, addr + size, off, n))
lo = min(c[0] for c in code); hi = max(c[1] for c in code)

def in_code(a):
    return any(c[0] <= a < c[1] for c in code)

def owner(a):
    i = bisect.bisect_right(starts, a) - 1
    return i if i >= 0 and a < ends[i] else None

hits = defaultdict(list)     # target -> [(kind, where)]
for s, e, off, n in data:
    for k in range(0, (e - s) & ~3, 4):
        w, = struct.unpack_from("<I", elf, off + k)
        if lo <= w < hi and not w & 3 and in_code(w):
            hits[w].append(("data:" + n, s + k))
for s, e, off, n in code:
    words = struct.unpack_from("<%dI" % ((e - s) // 4), elf, off)
    for k, w in enumerate(words):
        if w >> 26 != 0x0F:           # lui
            continue
        rt = (w >> 16) & 31; up = (w & 0xFFFF) << 16
        for j in range(k + 1, min(k + 12, len(words))):
            v = words[j]; op = v >> 26
            if op in (0x09, 0x0D) and (v >> 21) & 31 == rt:    # addiu / ori from the lui's register
                imm = v & 0xFFFF
                t = (up + (imm - 0x10000 if op == 0x09 and imm & 0x8000 else imm)) & 0xFFFFFFFF
                if lo <= t < hi and not t & 3 and in_code(t):
                    hits[t].append(("lui+%s" % ("addiu" if op == 0x09 else "ori"), s + j * 4))
                break
            if (v >> 16) & 31 == rt and op not in (0x2B, 0x23, 0x2B, 0x29, 0x28, 0x3F, 0x37, 0x31, 0x39):
                break                 # the register was overwritten (stores/loads through it keep it)

new_starts, bodies = [], []
for t in sorted(hits):
    if t in startset:
        continue
    i = owner(t)
    (bodies if i is not None else new_starts).append((t, i))

with open(ROOT + r"\build\ptrscan.txt", "w", encoding="utf-8") as out:
    def p(s=""):
        print(s); out.write(s + "\n")
    p("code 0x%08X-0x%08X in %s; data sections %s" % (lo, hi, [c[3] for c in code], [d[3] for d in data]))
    p("pointer targets into code: %d distinct; on a function start: %d; into a function body: %d; "
      "on code no function covers: %d" % (len(hits), sum(1 for t in hits if t in startset), len(bodies),
                                          len(new_starts)))
    p("\n== on code no function covers (would be missing functions) ==")
    for t, _ in new_starts:
        p("0x%08X  %s" % (t, ", ".join("%s@0x%08X" % h for h in hits[t][:4])))
    p("\n== into a function body (jump-table cases, mid-function labels) - by function ==")
    by = defaultdict(list)
    for t, i in bodies:
        by[starts[i]].append(t)
    for f in sorted(by):
        kinds = sorted({h[0] for t in by[f] for h in hits[t]})
        p("0x%08X: %d targets (%s)" % (f, len(by[f]), ", ".join(kinds)))
