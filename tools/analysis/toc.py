"""parse GoW II GODOFWAR.TOC: u32 count, then 36-byte entries (name[24], size, part, sector). usage: toc.py toc [csv]"""
import struct,sys,collections
d=open(sys.argv[1],'rb').read(); n,=struct.unpack_from('<I',d,0)
E=[]
for i in range(n):
    name,size,part,sec=struct.unpack_from('<24sIII',d,4+36*i)
    E.append((name.split(b'\0')[0].decode(),size,part,sec))
print('entries',n,'bytes used',4+36*n,'of',len(d))
ext=collections.Counter(e[0].rsplit('.',1)[-1] for e in E); print(ext.most_common())
parts=collections.Counter(e[2] for e in E); print('parts',parts)
for p in sorted(parts):
    L=[e for e in E if e[2]==p]; print(p,'max end sector',max(e[3]+(e[1]+2047)//2048 for e in L))
if len(sys.argv)>2:
    with open(sys.argv[2],'w') as o:
        for e in E: o.write('%s,%d,%d,%d\n'%e)
