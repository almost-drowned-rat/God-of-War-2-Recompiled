"""capstone MIPS disasm of a PS2 ELF range. usage: dis.py elf lo hi"""
import struct, sys, capstone
elf=open(sys.argv[1],'rb').read(); lo=int(sys.argv[2],16); hi=int(sys.argv[3],16)
phoff,=struct.unpack_from('<I',elf,0x1C); phnum,=struct.unpack_from('<H',elf,0x2C)
md=capstone.Cs(capstone.CS_ARCH_MIPS, capstone.CS_MODE_MIPS64|capstone.CS_MODE_LITTLE_ENDIAN)
for i in range(phnum):
    t,off,va,pa,fsz,msz=struct.unpack_from('<6I',elf,phoff+i*32)
    if t==1 and va<=lo<va+fsz:
        b=elf[off+lo-va:off+hi-va]
        for k in range(0,len(b),4):
            ins=list(md.disasm(b[k:k+4],lo+k))
            w=struct.unpack_from('<I',b,k)[0]
            print(f'{lo+k:08X}: {w:08X}  '+(f'{ins[0].mnemonic} {ins[0].op_str}' if ins else '?'))
