#!/usr/bin/env python3
"""An m-ex stage file without its compiled console code: drops the roots grFunction and itFunction and every object
only they reach, moves the rest together (each keeps its place in 32 bytes) and writes a whole archive again.
Run it before split_dat.py. Made src/sourceport/game/akaneia/assets/GrMVb from Akaneia's court.

    python tools/training_ce/strip_mex_code.py <in .dat> <out .dat>
"""
import struct,sys
b=open(sys.argv[1],'rb').read()
f,d,nr,nro,nrf=struct.unpack('>5I',b[:20]); D=bytearray(b[32:32+d]); rel=[struct.unpack_from('>I',b,32+d+i*4)[0] for i in range(nr)]
st=32+d+nr*4; ss=st+8*(nro+nrf); roots=[]
for i in range(nro):
    o,s=struct.unpack_from('>2I',b,st+i*8); roots.append((o,b[ss+s:b.index(b'\0',ss+s)].decode()))
import bisect
val={r:struct.unpack_from('>I',D,r)[0] for r in rel}
starts=sorted({0,d}|set(val.values())|{o for o,_ in roots}); rs=sorted(rel)
def reach(rr):
    seen=set(); st=[o for o in rr]
    while st:
        o=st.pop(); i=bisect.bisect_right(starts,o)-1; s=starts[i]
        if s in seen or s==d: continue
        seen.add(s); e=starts[i+1]
        for r in rs[bisect.bisect_left(rs,s):bisect.bisect_left(rs,e)]: st.append(val[r])
    return seen
CODE=('grFunction','itFunction')
keep=reach([o for o,n in roots if n not in CODE]); code=reach([o for o,n in roots if n in CODE])
size=lambda s: starts[bisect.bisect_right(starts,s)]-s
only=sorted(code-keep); print('kept',sum(map(size,keep)),'code only',len(only),sum(map(size,only)),'both',len(code&keep),'neither',sum(size(s) for s in starts[:-1] if s not in keep and s not in code))
print('code from',hex(only[0]),'to',hex(only[-1]+size(only[-1])),'last kept',hex(max(keep)),hex(max(keep)+size(max(keep))),'data',hex(d))
drop=set(only); out=bytearray(); mp={}
for i,s in enumerate(starts[:-1]):
    if s in drop: continue
    while len(out)%32!=s%32: out.append(0)
    mp[s]=len(out); out+=D[s:starts[i+1]]
nrel=[]
for r in rs:
    s=starts[bisect.bisect_right(starts,r)-1]
    if s in drop: continue
    n=mp[s]+r-s; struct.pack_into('>I',out,n,mp[val[r]]); nrel.append(n)
while len(out)%4: out.append(0)
names=b''; syms=b''
for o,n in roots:
    if n in CODE: continue
    syms+=struct.pack('>2I',mp[o],len(names)); names+=n.encode()+b'\0'
body=bytes(out)+b''.join(struct.pack('>I',r) for r in nrel)+syms+names
open(sys.argv[2],'wb').write(struct.pack('>5I',32+len(body),len(out),len(nrel),len(syms)//8,0)+bytes(12)+body); print(len(body)+32)
