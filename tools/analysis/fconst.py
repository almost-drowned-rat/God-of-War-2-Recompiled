"""count float constants as data words and as lui(+ori) pairs. usage: fconst.py elf"""
import struct,sys
e=open(sys.argv[1],'rb').read(); phoff,=struct.unpack_from('<I',e,0x1C); t,off,va,pa,fsz,msz=struct.unpack_from('<6I',e,phoff)
W={va+k:struct.unpack_from('<I',e,off+k)[0] for k in range(0,fsz-3,4)}
C={'1/60':1/60,'1/50':1/50,'1/30':1/30,'1/25':1/25,'60':60.,'50':50.,'30':30.,'25':25.,'1.2':1.2,'0.8333':5/6,'59.94':59.94,'29.97':29.97}
for n,v in C.items():
    bits=struct.unpack('<I',struct.pack('<f',v))[0]
    data=[a for a,w in W.items() if w==bits]
    code=[]
    for a,w in W.items():
        if w>>26==15 and (w&0xFFFF)==bits>>16:
            r=(w>>16)&31; lo=bits&0xFFFF
            if lo==0: code.append(a); continue
            for b in range(a+4,a+40,4):
                y=W.get(b,0)
                if y>>26==13 and ((y>>21)&31)==r and (y&0xFFFF)==lo: code.append(a); break
    print(f'{n:7s} {bits:08X} data={len(data):3d} code={len(code):3d}', ' '.join(hex(x) for x in code[:12]))
