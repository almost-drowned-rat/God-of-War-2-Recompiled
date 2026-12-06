"""find string VA(s) and code refs (lui/addiu pairs + data words). usage: strref.py elf string"""
import struct,sys
elf=open(sys.argv[1],'rb').read(); s=sys.argv[2].encode()
phoff,=struct.unpack_from('<I',elf,0x1C); t,off,va,pa,fsz,msz=struct.unpack_from('<6I',elf,phoff)
words={va+k:struct.unpack_from('<I',elf,off+k)[0] for k in range(0,fsz-3,4)}
i=-1
while True:
    i=elf.find(s,i+1)
    if i<0: break
    a=va+i-off; print(f'string at 0x{a:08X}')
    hi=(a+0x8000)>>16; lo=(a-(hi<<16))&0xFFFF
    for x,w in words.items():
        if w==a: print(f'  data ref 0x{x:08X}')
        if w>>26==15 and (w&0xFFFF)==hi:
            r=(w>>16)&31
            for b in range(x+4,x+4*30,4):
                y=words.get(b,0)
                if y>>26 in (9,13) and ((y>>21)&31)==r and (y&0xFFFF)==lo: print(f'  code ref lui 0x{x:08X} addiu 0x{b:08X}'); break
