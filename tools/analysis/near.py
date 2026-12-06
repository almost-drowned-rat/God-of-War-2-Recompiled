"""find function start (addiu sp,sp,-N) before addr, list j/jal callers with context. usage: near.py elf addr [back]"""
import struct, sys, importlib.util
elf=open(sys.argv[1],'rb').read(); addr=int(sys.argv[2],16); back=int(sys.argv[3]) if len(sys.argv)>3 else 20
phoff,=struct.unpack_from('<I',elf,0x1C); phnum,=struct.unpack_from('<H',elf,0x2C); words={}
for i in range(phnum):
    t,off,va,pa,fsz,msz=struct.unpack_from('<6I',elf,phoff+i*32)
    if t==1:
        for k in range(0,fsz-3,4): words[va+k]=struct.unpack_from('<I',elf,off+k)[0]
a=addr
while not ((words.get(a,0)>>16)==0x27BD and (words[a]&0x8000)): a-=4
print(f'start 0x{a:08X}')
j=0x08000000|((a>>2)&0x3FFFFFF); jal=0x0C000000|((a>>2)&0x3FFFFFF)
for c in sorted(x for x,w in words.items() if w in (j,jal)):
    print(f'-- caller 0x{c:08X}')
    for x in range(c-back*4,c+8,4): print(f'  {x:08X}: {words.get(x,0):08X}')
