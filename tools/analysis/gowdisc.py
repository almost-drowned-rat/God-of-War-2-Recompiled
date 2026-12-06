"""read-only access to GoW II disc files via GODOFWAR.TOC. .iso direct; .chd (US DVD 2048-byte units, EU CD 2448-byte units) via chdman extractraw ranges.
TOC: u32 n; n x (name[24], size, count, idx); then u32 locations; loc<1e7 = PART1 sector, else PART2 sector loc-1e7."""
import struct,subprocess,os,tempfile
CHDMAN=os.environ.get('CHDMAN','chdman')   # MAME's chdman (the CHDMAN environment variable, else on PATH)
class Disc:
    def __init__(s,path,toc,part1_lba,part2_abs_lba,unit=2048):
        s.path=path; s.unit=unit; s.p1=part1_lba; s.p2=part2_abs_lba
        d=open(toc,'rb').read(); n,=struct.unpack_from('<I',d,0); base=4+36*n
        arr=struct.unpack_from('<%dI'%((len(d)-base)//4),d,base); s.files={}
        for i in range(n):
            nm,size,cnt,idx=struct.unpack_from('<24sIII',d,4+36*i)
            s.files[nm.split(b'\0')[0].decode()]=(size,list(arr[idx:idx+cnt]))
    def sector(s,loc): return s.p1+loc if loc<10_000_000 else s.p2+loc-10_000_000
    def read_abs(s,sec,nbytes):
        if not s.path.lower().endswith('.chd'):
            with open(s.path,'rb') as f: f.seek(sec*2048); return f.read(nbytes)
        nsec=(nbytes+2047)//2048
        fd,tmp=tempfile.mkstemp(suffix='.raw'); os.close(fd); os.remove(tmp)
        subprocess.run([CHDMAN,'extractraw','-i',s.path,'-o',tmp,'--inputstartbyte',str(sec*s.unit),'--inputbytes',str(nsec*s.unit)],check=True,capture_output=True)
        raw=open(tmp,'rb').read(); os.remove(tmp)
        return b''.join(raw[i*s.unit:i*s.unit+2048] for i in range(nsec))[:nbytes]
    def read(s,name,nbytes=None,offset=0):
        size,locs=s.files[name]; nbytes=size-offset if nbytes is None else min(nbytes,size-offset)
        sec=s.sector(locs[0])+offset//2048
        return s.read_abs(sec,nbytes+offset%2048)[offset%2048:]
