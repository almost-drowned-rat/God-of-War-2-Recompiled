"""Likely branches whose delay slot writes a register that the fall-through path reads first (2026-11-25).

A likely branch (beql/bnel/blezl/bgtzl/bltzl/bgezl/bltzall/bgezall, bc1fl/bc1tl) runs its delay slot only when it is
taken. If the slot writes rX and the path that falls through reads rX before writing it, the fall-through needs rX's
value from BEFORE the branch - a lifter that counts the slot as always run sees that value as dead and may drop the
instruction that set it (found 2026-11-25 at 0x24B540: `bnel` with `move $a0,$s2` in the slot, `sw $v0,4($a0)` on the
fall-through; `addiu $a0,$sp,0xc0` was dropped - an endless loop in 0x24AC80).

usage: python -I likely_slot.py [--all]   lists each site: branch, slot, the first fall-through read, function.
Integer registers only ($1..$31; HI/LO and FPRs not followed). The fall-through is followed straight on for up to
48 instructions, up to and including the first branch or jump (its delay slot too).
"""
import bisect, json, os, struct, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "games", "gow2")
elf = open(ROOT + r"\extracted\SCES_542.06", "rb").read()
fj = json.load(open(ROOT + r"\build\functions.json"))
F = sorted(fj["functions"], key=lambda f: f["addr"])
A = [f["addr"] for f in F]


def segments():
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phnum, = struct.unpack_from("<H", elf, 0x2C)
    for i in range(phnum):
        t, off, v, pa, fsz, msz = struct.unpack_from("<6I", elf, phoff + i * 32)
        if t == 1:
            yield off, v, fsz


def word_at(va):
    for off, v, fsz in segments():
        if v <= va < v + fsz:
            return struct.unpack_from("<I", elf, off + va - v)[0]
    return None


def rw(w):
    """(reads, writes, kind) for an instruction word; kind: 'likely', 'branch', 'jump' or ''."""
    op, rs, rt, rd, sa, fn = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31, w & 63
    R, W = set(), set()
    kind = ""
    if op == 0:                                   # SPECIAL
        if fn in (0x00, 0x02, 0x03, 0x38, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F):      # shifts by sa: rt -> rd
            R, W = {rt}, {rd}
        elif fn == 0x08:                          # jr
            R, kind = {rs}, "jump"
        elif fn == 0x09:                          # jalr
            R, W, kind = {rs}, {rd}, "jump"
        elif fn in (0x0C, 0x0D, 0x0F):            # syscall, break, sync
            pass
        elif fn in (0x10, 0x12):                  # mfhi, mflo
            W = {rd}
        elif fn in (0x11, 0x13):                  # mthi, mtlo
            R = {rs}
        elif fn in (0x18, 0x19, 0x1A, 0x1B):      # mult/multu (R5900: rd too), div/divu
            R, W = {rs, rt}, ({rd} if fn in (0x18, 0x19) else set())
        elif fn in (0x0A, 0x0B):                  # movz, movn: rd kept or replaced - read too
            R, W = {rs, rt, rd}, {rd}
        else:                                     # the three-register ALU ops (and the shifts by register)
            R, W = {rs, rt}, {rd}
    elif op == 1:                                 # REGIMM
        R = {rs}
        if rt in (0x02, 0x03, 0x12, 0x13):
            kind = "likely"
        elif rt in (0x00, 0x01, 0x10, 0x11):
            kind = "branch"
        if rt in (0x10, 0x11, 0x12, 0x13):
            W = {31}
    elif op in (0x02, 0x03):                      # j, jal
        kind = "jump"
        if op == 0x03:
            W = {31}
    elif op in (0x04, 0x05):                      # beq, bne
        R, kind = {rs, rt}, "branch"
    elif op in (0x06, 0x07):                      # blez, bgtz
        R, kind = {rs}, "branch"
    elif op in (0x14, 0x15):                      # beql, bnel
        R, kind = {rs, rt}, "likely"
    elif op in (0x16, 0x17):                      # blezl, bgtzl
        R, kind = {rs}, "likely"
    elif op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x18, 0x19):   # addi(u), slti(u), andi, ori, xori, daddi(u)
        R, W = {rs}, {rt}
    elif op == 0x0F:                              # lui
        W = {rt}
    elif op == 0x11:                              # COP1
        if rs == 0x08:                            # bc1f/bc1t(l)
            kind = "likely" if rt & 2 else "branch"
        elif rs in (0x00, 0x02):                  # mfc1, cfc1
            W = {rt}
        elif rs in (0x04, 0x06):                  # mtc1, ctc1
            R = {rt}
    elif op == 0x12:                              # COP2 (VU0 macro)
        if rs in (0x01, 0x02):                    # qmfc2, cfc2
            W = {rt}
        elif rs in (0x05, 0x06):                  # qmtc2, ctc2
            R = {rt}
        elif rs == 0x08:
            kind = "likely" if rt & 2 else "branch"
    elif op == 0x1C:                              # MMI: rd from rs, rt (most of them)
        R, W = {rs, rt}, {rd}
    elif op in (0x1A, 0x1B, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x37):   # loads: rs -> rt
        R, W = {rs}, {rt}
        if op in (0x1A, 0x1B, 0x22, 0x26):        # ldl/ldr/lwl/lwr merge into rt
            R = {rs, rt}
    elif op in (0x1F, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x3F):     # stores
        R = {rs, rt}
    elif op in (0x31, 0x36, 0x39, 0x3E, 0x2F, 0x33):  # lwc1, lqc2, swc1, sqc2, cache, pref: the base only
        R = {rs}
    R.discard(0)
    W.discard(0)
    return R, W, kind


def containing(a):
    i = bisect.bisect_right(A, a) - 1
    return F[i] if i >= 0 else None


def main():
    sites = []
    for f in F:
        for x in range(f["addr"], f["end"], 4):
            w = word_at(x)
            if w is None:
                continue
            _, _, kind = rw(w)
            if kind != "likely":
                continue
            slot = word_at(x + 4)
            _, slot_writes, _ = rw(slot)
            if not slot_writes:
                continue
            # the fall-through, from x+8
            live = set(slot_writes)
            at = x + 8
            for n in range(48):
                ww = word_at(at)
                if ww is None or at >= f["end"]:
                    break
                r, wr, k = rw(ww)
                hit = r & live
                if hit:
                    sites.append((x, w, slot, at, sorted(hit), f["addr"]))
                    break
                live -= wr
                if not live:
                    break
                if k in ("branch", "jump", "likely"):
                    rs2, _, _ = rw(word_at(at + 4) or 0)   # its delay slot reads too (the always-run kinds)
                    if k != "likely" and rs2 & live:
                        sites.append((x, w, slot, at + 4, sorted(rs2 & live), f["addr"]))
                    break
                at += 4
    # The value the fall-through needs: the register's last write before the branch (up to 16 instructions back).
    # `addiu rX, $sp, imm` there is the 0x24B540 case (a stack address the lifter folds into the store's address).
    only_sp = "--sp" in sys.argv
    shown = 0
    lines = []
    for x, w, slot, at, regs, fa in sites:
        prior = []
        for reg in regs:
            a = x - 4
            while a >= fa and a >= x - 64:
                pw = word_at(a)
                _, pwr, _ = rw(pw)
                if reg in pwr:
                    from_sp = (pw >> 26) in (0x09, 0x19) and ((pw >> 21) & 31) == 29
                    prior.append((reg, a, pw, from_sp))
                    break
                a -= 4
        sp_case = any(p[3] for p in prior)
        if only_sp and not sp_case:
            continue
        shown += 1
        lines.append("  %08X %08X slot %08X - fall-through reads $%s at %08X (function %08X)%s" %
                     (x, w, slot, ",$".join(str(r) for r in regs), at, fa,
                      "".join("; $%d set at %08X by %08X%s" % (r, a, pw, " = addiu from $sp" if s else "")
                              for r, a, pw, s in prior)))
    print("%d likely branches whose slot writes a register the fall-through reads first%s:" %
          (shown, " (its value from addiu $sp)" if only_sp else ""))
    print("\n".join(lines))


if __name__ == "__main__":
    main()
