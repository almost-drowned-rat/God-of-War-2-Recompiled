"""PSS video headers per region: MPEG-2 sequence header (size, frame rate) + audio stream ids. usage: pssinfo.py us|eu"""
import os,sys,struct; sys.path.insert(0,'tools')
from gowdisc import Disc
R=sys.argv[1]
# the disc images: GOW2_US_CHD / GOW2_EU_CHD
d=Disc(os.environ['GOW2_US_CHD'],'us/GODOFWAR.TOC',1654,2083872+267) if R=='us' else \
  Disc(os.environ['GOW2_EU_CHD'],'eu/GODOFWAR.TOC',1670,2081163,unit=2448)
FR={1:'23.976',2:'24',3:'25',4:'29.97',5:'30',6:'50',7:'59.94',8:'60'}
for n in sorted(k for k in d.files if k.endswith('.PSS')):
    b=d.read(n,256*1024); i=b.find(b'\x00\x00\x01\xb3')
    w=(b[i+4]<<4)|(b[i+5]>>4); h=((b[i+5]&15)<<8)|b[i+6]; fr=FR.get(b[i+7]&15,'?')
    # count picture start codes in first 256k and GOP / field info: picture_coding_extension progressive_frame etc skipped
    aud=sorted(set(b[j+3] for j in range(len(b)-4) if b[j:j+3]==b'\x00\x00\x01' and b[j+3] in (0xBD,0xC0)))
    print(f'{n:24s} {d.files[n][0]/1e6:8.1f} MB  {w}x{h} @ {fr} fps  audio ids {[hex(a) for a in aud]}')
