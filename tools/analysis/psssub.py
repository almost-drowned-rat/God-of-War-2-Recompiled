"""PSS 0xBD substreams + audio header (PS2 SShd) in first 2 MB of a movie. usage: psssub.py us|eu NAME"""
import os,sys,struct,collections; sys.path.insert(0,'tools')
from gowdisc import Disc
R,N=sys.argv[1],sys.argv[2]
# the disc images: GOW2_US_CHD / GOW2_EU_CHD
d=Disc(os.environ['GOW2_US_CHD'],'us/GODOFWAR.TOC',1654,2083872+267) if R=='us' else \
  Disc(os.environ['GOW2_EU_CHD'],'eu/GODOFWAR.TOC',1670,2081163,unit=2448)
b=d.read(N,2*1024*1024); i=0; c=collections.Counter(); hdr={}
pts=[]
while True:
    i=b.find(b'\x00\x00\x01',i)
    if i<0 or i+9>len(b): break
    sid=b[i+3]
    if sid in (0xBD,0xE0):
        L=struct.unpack_from('>H',b,i+4)[0]; hl=b[i+8]; p=i+9+hl
        if sid==0xBD:
            sub=b[p]; c[sub]+=1
            if sub not in hdr: hdr[sub]=b[p:p+40]
        i+=6+L; continue
    i+=4
for s,n in sorted(c.items()): print(hex(s),n,hdr[s][:4].hex(),hdr[s][4:40])
