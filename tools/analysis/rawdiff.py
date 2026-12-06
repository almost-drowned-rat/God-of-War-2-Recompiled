"""align two files by unique 8-word windows (4-byte words, any alignment of the delta in words), report differing
words and timing-like pairs (60/50 ints, float ratio 1.2). usage: rawdiff.py a b"""
import struct,sys,collections
def words(p):
    d=open(p,'rb').read(); d=d[:len(d)//4*4]; return list(struct.unpack('<%dI'%(len(d)//4),d))
A=words(sys.argv[1]); B=words(sys.argv[2]); K=8
idx={}
dup=set()
for i in range(len(B)-K):
    t=tuple(B[i:i+K])
    if t in idx: dup.add(t)
    else: idx[t]=i
cur=None; aligned=0; diff=0; hits=collections.Counter(); ex=[]
INT={(60,50):'int60/50',(30,25):'int30/25',(120,100):'int120/100'}
fl=lambda w: struct.unpack('<f',struct.pack('<I',w))[0]
for i in range(len(A)-K):
    t=tuple(A[i:i+K])
    if t in idx and t not in dup: cur=idx[t]-i
    if cur is None or not 0<=i+cur<len(B): continue
    aligned+=1; a,b=A[i],B[i+cur]
    if a==b: continue
    diff+=1; h=INT.get((a,b))
    if not h:
        fa,fb=fl(a),fl(b)
        if fb and 1e-3<abs(fa)<1e5 and 1e-3<abs(fb)<1e5:
            r=fa/fb
            if abs(r-1.2)<0.0015: h='f x1.2'
            elif abs(r-1/1.2)<0.0015: h='f /1.2'
    if h: hits[h]+=1; ex.append((i*4,(i+cur)*4,a,b,fl(a),fl(b),h))
print(f'words {len(A)} aligned {aligned} differing {diff} timing-like {dict(hits)}')
for e in ex[:8]: print('  US+0x%X EU+0x%X %08X %08X %.5g %.5g %s'%e)
