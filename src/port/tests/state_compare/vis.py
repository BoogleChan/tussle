import struct,collections,sys,glob
def arch(b):
    fsz,dsz,nrel,nroot,nref=struct.unpack(">5I",b[:20]); d=b[0x20:0x20+dsz]
    roots=[struct.unpack(">II",b[0x20+dsz+nrel*4+i*8:0x20+dsz+nrel*4+i*8+8]) for i in range(nroot)]
    return d,roots
def nm(d,p):
    e=d.index(b"\0",p); return d[p:e].decode("latin1").split("ACTION_")[-1].replace("_figatree","")
for code in sys.argv[1:]:
    d,roots=arch(open("Pl%s.dat"%code,"rb").read()); ft=roots[0][0]; tab,=struct.unpack(">I",d[ft+0xC:ft+0x10]); aj=open("Pl%sAJ.dat"%code,"rb").read()
    byj=collections.defaultdict(list); total=0
    for i in range(400):
        e=d[tab+i*0x18:tab+i*0x18+0x18]
        if len(e)<0x18: break
        name,off,size,scr,fl,x14=struct.unpack(">6I",e)
        if name>len(d): break
        if not size or off+size>len(aj) or struct.unpack(">I",aj[off:off+4])[0]!=size: continue
        total+=1
        ad,ar=arch(aj[off:off+size]); t=ar[0][0]
        typ,x4,frames,nodes,tracks=struct.unpack(">iIfII",ad[t:t+20])
        k=0;j=0
        while ad[nodes+j]!=0xFF:
            for q in range(ad[nodes+j]):
                ty=ad[tracks+k*12+4]
                if ty in (11,12): byj[(j,ty)].append(nm(d,name))
                k+=1
            j+=1
    print(code,"anims",total,{k:(len(v),v[:6]) for k,v in sorted(byj.items())})
