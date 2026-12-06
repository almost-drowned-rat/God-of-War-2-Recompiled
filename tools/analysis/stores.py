"""find lui X / store off(reg) pairs hitting a target address (within 40 insns), plus initial data value.
usage: stores.py elf addr"""
import struct,sys
elf=open(sys.argv[1],'rb').read(); tgt=int(sys.argv[2],16)
phoff,=struct.unpack_from('<I',elf,0x1C); phnum,=struct.unpack_from('<H',elf,0x2C); words={}
for i in range(phnum):
    t,off,va,pa,fsz,msz=struct.unpack_from('<6I',elf,phoff+i*32)
    print(f'seg va=0x{va:X} fsz=0x{fsz:X} msz=0x{msz:X}')
    if t==1:
        for k in range(0,fsz-3,4): words[va+k]=struct.unpack_from('<I',elf,off+k)[0]
print('init word', hex(words.get(tgt&~3,-1)))
hi=(tgt+0x8000)>>16; lo=(tgt-(hi<<16))&0xFFFF
ST={40:'sb',41:'sh',43:'sw',63:'sd',32:'lb',33:'lh',35:'lw',36:'lbu',37:'lhu',55:'ld'}
for a,w in sorted(words.items()):
    if w>>26==15 and (w&0xFFFF)==hi:
        r=(w>>16)&31
        for b in range(a+4,a+4*40,4):
            x=words.get(b,0); op=x>>26
            if op in ST and ((x>>21)&31)==r and (x&0xFFFF)==lo:
                print(f'0x{b:08X} {ST[op]} (lui at 0x{a:08X})')
