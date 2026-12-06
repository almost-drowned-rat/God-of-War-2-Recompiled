"""align US and EU ELFs by unique masked 8-word windows; list instructions equal except the immediate.
usage: immdiff.py us_elf eu_elf out.txt"""
import struct,sys,collections
def load(p):
    e=open(p,'rb').read(); phoff,=struct.unpack_from('<I',e,0x1C); t,off,va,pa,fsz,msz=struct.unpack_from('<6I',e,phoff)
    n=fsz//4; return va,list(struct.unpack_from('<%dI'%n,e,off))
uva,U=load(sys.argv[1]); eva,E=load(sys.argv[2])
IMM={9,10,11,12,13,15,35,43,49,57,32,33,36,37,40,41,55,63,24,25}
def mask(w):
    op=w>>26
    if op in (2,3): return op<<26
    if op in IMM or op in (1,4,5,6,7,20,21,22,23): return w&0xFFFF0000
    return w
MU=[mask(w) for w in U]; ME=[mask(w) for w in E]
K=8
idx=collections.defaultdict(list)
for i in range(len(ME)-K): idx[tuple(ME[i:i+K])].append(i)
delta=[None]*len(U); cur=None
for i in range(len(MU)-K):
    l=idx.get(tuple(MU[i:i+K]))
    if l and len(l)==1: cur=l[0]-i
    delta[i]=cur
pairs=collections.Counter(); rows=[]
for i,w in enumerate(U):
    d=delta[i]
    if d is None or not 0<=i+d<len(E): continue
    x=E[i+d]
    if w!=x and MU[i]==ME[i+d] and (w>>26) in IMM and (w>>26) not in (15,35,43,49,57,32,33,36,37,40,41,55,63):
        a,b=w&0xFFFF,x&0xFFFF
        pairs[(w>>26,a,b)]+=1
        rows.append((uva+4*i,eva+4*(i+d),w>>26,a,b))
names={9:'addiu',10:'slti',11:'sltiu',12:'andi',13:'ori',24:'daddi',25:'daddiu'}
with open(sys.argv[3],'w') as o:
    for r in rows: o.write(f'US 0x{r[0]:08X} EU 0x{r[1]:08X} {names.get(r[2],r[2])} {r[3]} -> {r[4]}\n')
for (op,a,b),c in pairs.most_common(60):
    print(f'{names.get(op,op):7s} {a:6d} -> {b:6d}  x{c}')
