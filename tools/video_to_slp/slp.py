import struct,sys,numpy as np
def load(path):
    d=open(path,'rb').read()
    i=d.index(b'raw[$U#l')+8; n=struct.unpack('>I',d[i:i+4])[0]; p=i+4; end=p+n if n else len(d)
    assert d[p]==0x35; sz={0x35:d[p+1]}
    for k in range(p+2,p+1+d[p+1],3): sz[d[k]]=struct.unpack('>H',d[k+1:k+3])[0]
    p+=1+d[p+1]; ev=[]
    while p<end:
        c=d[p]
        if c not in sz: break
        ev.append((c,d[p+1:p+1+sz[c]])); p+=1+sz[c]
    return ev
def f(b,o): return struct.unpack('>f',b[o:o+4])[0]
def parse(path):
    r=dict(pre={},post={},seed={},items=0); 
    for c,b in load(path):
        if c==0x36:
            r['start']=b; r['ver']=tuple(b[0:3]); r['info']=b[4:4+0x138]; r['rseed']=struct.unpack('>I',b[0x13C:0x140])[0]
        elif c in(0x37,0x38):
            fr=struct.unpack('>i',b[0:4])[0]; k=(fr,b[4],b[5]); (r['pre'] if c==0x37 else r['post'])[k]=b
        elif c==0x3A: r['seed'][struct.unpack('>i',b[0:4])[0]]=struct.unpack('>I',b[4:8])[0]
        elif c==0x3B: r['items']+=1
    return r
if __name__=='__main__':
    import glob
    for q in sorted(glob.glob(sys.argv[1])):
        try:
            r=parse(q); inf=r['info']; st=struct.unpack('>H',inf[0xE:0x10])[0]
            pl=[(i,inf[0x60+0x24*i],inf[0x61+0x24*i]) for i in range(4) if inf[0x61+0x24*i]!=3]
            last=max(k[0] for k in r['post'])
            print(q[-19:-4],r['ver'],'stage',st,'pl(port,char,type)',pl,'last',last,'items',r['items'])
        except Exception as e: print(q[-19:-4],'ERR',e)
