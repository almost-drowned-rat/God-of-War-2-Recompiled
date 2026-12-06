"""word-level differences of one chunk US vs EU, as int and float. usage: wadword.py us.wad eu.wad CHUNK [max]"""
import struct,sys
sys.path.insert(0,'tools')
def chunks(d):
    i=0; out={}
    while i+32<=len(d):
        tag,fl,size=struct.unpack_from('<HHI',d,i); name=d[i+8:i+32].split(b'\0')[0].decode('latin1')
        out.setdefault(name,d[i+32:i+32+size]); i=(i+32+size+15)&~15
    return out
A=chunks(open(sys.argv[1],'rb').read())[sys.argv[3]]; B=chunks(open(sys.argv[2],'rb').read())[sys.argv[3]]
mx=int(sys.argv[4]) if len(sys.argv)>4 else 40; c=0
for k in range(0,min(len(A),len(B))-3,4):
    a,b=A[k:k+4],B[k:k+4]
    if a!=b:
        ia,ib=struct.unpack('<I',a)[0],struct.unpack('<I',b)[0]; fa,fb=struct.unpack('<f',a)[0],struct.unpack('<f',b)[0]
        print(f'+0x{k:05X}  {ia:08X} {ib:08X}  int {ia} {ib}  f {fa:.6g} {fb:.6g}' + (f'  ratio {fa/fb:.4f}' if fb else ''))
        c+=1
        if c>=mx: break
