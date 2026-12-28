#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Reads HAL sysdolphin archives (Melee's .dat/.usd): models with joints, meshes, skins, morph shapes, materials,
pictures and every animation track, as plain Python data ready for JSON. A module: pack.py is the program.

    from hsd_archive import Archive
    a = Archive(open("GmTou1p.usd", "rb").read());  s = a.scene();  s["models"][0]      # a.imgs: its pictures

Names: j joint, p parent, fl flags, r/s/t rotation/scale/translation, an animation {end, tr:[{t: track kind, k: keys
[frame, op, value, slope]}]}, d draw objects (rm render mode, dif/amb/spc/al material, pe blending, tex, mesh). Layouts:
the decomp's src/sysdolphin/baselib. Not handled: splines, particles, instances, line and point primitives, and a
model's animations after its first. Needs NumPy.
"""
import struct
from gx_textures import decode, size_of

class Archive:
    def __init__(s,f):   # f: the file's bytes
        be=lambda o:struct.unpack('>I',f[o:o+4])[0]
        ds,nr,nroot,nref=be(4),be(8),be(12),be(16); s.d=f[0x20:0x20+ds]; o=0x20+ds+nr*4
        s.rel=set(be(0x20+ds+k*4) for k in range(nr)); st=o+(nroot+nref)*8; s.roots={}
        for i in range(nroot):
            off,n=be(o+i*8),be(o+i*8+4); s.roots[f[st+n:f.index(b'\0',st+n)].decode()]=off
        s.img={}; s.imgs=[]
    def u32(s,o):return struct.unpack_from('>I',s.d,o)[0]
    def s32(s,o):return struct.unpack_from('>i',s.d,o)[0]
    def u16(s,o):return struct.unpack_from('>H',s.d,o)[0]
    def u8(s,o):return s.d[o]
    def f(s,o):return struct.unpack_from('>f',s.d,o)[0]
    def v3(s,o):return [round(x,6) for x in struct.unpack_from('>3f',s.d,o)]
    # ---- images
    def image(s,im,tl):
        k=(im,tl)
        if k in s.img:return s.img[k]
        data,w,h,fmt=s.u32(im),s.u16(im+4),s.u16(im+6),s.u32(im+8)
        rgba=decode(fmt,s.d[data:data+size_of(fmt,w,h)],w,h,s.d[s.u32(tl):s.u32(tl)+2*s.u16(tl+12)] if tl else None,s.u32(tl+4) if tl else 0)
        s.img[k]=len(s.imgs); s.imgs.append({'w':w,'h':h,'fmt':fmt,'rgba':rgba}); return s.img[k]
    # ---- tracks
    def aobj(s,a):
        if not a:return None
        fl,end,fo=s.u32(a),s.f(a+4),s.u32(a+8); tr=[]
        while fo:
            n,start,ty,fv,fs,ad=s.u32(fo+4),s.f(fo+8),s.u8(fo+12),s.u8(fo+13),s.u8(fo+14),s.u32(fo+16)
            tr.append({'t':ty,'k':s.fobj(ad,n,fv,fs,start)}); fo=s.u32(fo)
        return {'fl':fl,'end':end,'tr':tr}
    def fobj(s,p,n,fv,fs,start):
        d=s.d; e=p+n; keys=[]; t=-start
        def val(q,fr):
            ty,sh=fr>>5,fr&31
            if ty==0:return struct.unpack_from('<f',d,q)[0],q+4
            if ty==1:return struct.unpack_from('<h',d,q)[0]/(1<<sh),q+2
            if ty==2:return struct.unpack_from('<H',d,q)[0]/(1<<sh),q+2
            if ty==3:return struct.unpack_from('<b',d,q)[0]/(1<<sh),q+1
            return d[q]/(1<<sh),q+1
        while p<e:
            b=d[p];p+=1; op=b&15; cnt=(b>>4)&7; sft=3
            while b&0x80:
                b=d[p];p+=1; cnt|=(b&0x7f)<<sft; sft+=7
            cnt+=1
            for _ in range(cnt):
                if p>=e:break
                v=sl=0.0
                if op in(1,2,3,4,6): v,p=val(p,fv)
                if op in(4,5): sl,p=val(p,fs)
                keys.append([round(t,3),op,round(v,6),round(sl,6)])
                if op!=5:
                    w=0;sft2=0
                    while True:
                        b2=d[p];p+=1; w|=(b2&0x7f)<<sft2; sft2+=7
                        if not b2&0x80:break
                    t+=w
        return keys
    # ---- mesh
    def attr(s,vd):
        out=[]
        while s.u32(vd)!=0xff:
            out.append((s.u32(vd),s.u32(vd+4),s.u32(vd+8),s.u32(vd+12),s.u8(vd+16),s.u16(vd+18),s.u32(vd+20))); vd+=24
        return out
    def comp(s,o,ty,fr,n):
        r=[]
        for i in range(n):
            if ty==0:r.append(s.d[o+i]/(1<<fr))
            elif ty==1:r.append(struct.unpack_from('>b',s.d,o+i)[0]/(1<<fr))
            elif ty==2:r.append(s.u16(o+2*i)/(1<<fr))
            elif ty==3:r.append(struct.unpack_from('>h',s.d,o+2*i)[0]/(1<<fr))
            else:r.append(s.f(o+4*i))
        return r
    def color(s,o,ty):
        d=s.d
        if ty==0: v=s.u16(o); return [(v>>11)*255//31,((v>>5)&63)*255//63,(v&31)*255//31,255]
        if ty in(1,2): return [d[o],d[o+1],d[o+2],255]
        if ty==3: v=s.u16(o); return [((v>>i)&15)*17 for i in(12,8,4,0)]
        if ty==4: v=(d[o]<<16)|(d[o+1]<<8)|d[o+2]; return [((v>>i)&63)*255//63 for i in(18,12,6,0)]
        return list(d[o:o+4])
    def one(s,a,idx,direct=None):
        at,_,cnt,ty,fr,stride,base=a; o=direct if direct is not None else base+idx*stride
        if at==9: v=s.comp(o,ty,fr,3 if cnt else 2); return (v+[0])[:3]
        if at in(10,25): return s.comp(o,ty,{1:6,3:14}.get(ty,0),3)
        if at in(11,12): return s.color(o,ty)
        if at>=13: v=s.comp(o,ty,fr,2 if cnt else 1); return (v+[0])[:2]
    def pobj(s,p):
        at=s.attr(s.u32(p+8)); fl=s.u16(p+12); nd=s.u16(p+14)*32; q=s.u32(p+16); e=q+nd
        V=[];T=[]; 
        shape=None
        if fl&0x1000:   # POBJ_SHAPEANIM
            ss=s.u32(p+20); sfl,nsh,nv=s.u16(ss),s.u16(ss+2),s.u32(ss+4); pd=s.attr(s.u32(ss+8)); pil=s.u32(ss+12); nn=s.u32(ss+16); ndv=s.u32(ss+20); nil=s.u32(ss+24)
            shape={'fl':sfl,'p':[],'n':[]}
            def lst(desc,il,cnt):
                a=desc[0]; r=[]
                for k in range(nsh+1):
                    lp=s.u32(il+4*k); row=[]
                    for i in range(cnt):
                        ix=s.d[lp+i] if a[1]==2 else s.u16(lp+2*i)
                        row.append([round(x,5) for x in s.one(a,ix)])
                    r.append(row)
                return r
            shape['p']=lst(pd,pil,nv)
            if nn and ndv: shape['n']=lst(s.attr(ndv),nil,nn)
        while q<e:
            op=s.d[q]; q+=1
            if op==0:break
            n=s.u16(q); q+=2; pr=op&0xf8; vs=[]
            for _ in range(n):
                v={}
                for a in at:
                    if a[0]<9:
                        if a[0]==0: v['m']=s.d[q]
                        q+=1; continue
                    if a[1]==1:
                        v[a[0]]=s.one(a,0,q); sz={9:lambda:(3 if a[2] else 2)*(1,1,2,2,4)[a[3]],11:lambda:(2,3,4,2,3,4)[a[3]],12:lambda:(2,3,4,2,3,4)[a[3]]}.get(a[0],lambda:(2 if a[2] else 1)*(1,1,2,2,4)[a[3]])(); q+=sz; continue
                    if a[1]==2: ix=s.d[q]; q+=1
                    else: ix=s.u16(q); q+=2
                    if shape and a[0]==9: v['pi']=ix; v[9]=shape['p'][0][ix]
                    elif shape and a[0]==10 and shape['n']: v['ni']=ix; v[10]=shape['n'][0][ix]
                    else: v[a[0]]=s.one(a,ix)
                vs.append(v)
            b=len(V); V+=vs
            if pr==0x80: T+=[x for i in range(0,n-3,4) for x in(b+i,b+i+1,b+i+2,b+i,b+i+2,b+i+3)]
            elif pr==0x90: T+=range(b,b+n)
            elif pr==0x98: T+=[x for i in range(n-2) for x in((b+i,b+i+1,b+i+2) if i%2==0 else (b+i+1,b+i,b+i+2))]
            elif pr==0xa0: T+=[x for i in range(1,n-1) for x in(b,b+i,b+i+1)]
            elif pr in(0xa8,0xb0): pass
            else: raise Exception(hex(op))
        o={'fl':fl,'tri':list(T),'pos':[round(x,5) for v in V for x in v[9]]}
        if any(10 in v or 25 in v for v in V): o['nrm']=[round(x,4) for v in V for x in v.get(10,v.get(25,[0,0,1]))]
        if any(11 in v for v in V): o['col']=[x for v in V for x in v[11]]
        for t in range(8):
            if any(13+t in v for v in V): o['uv%d'%t]=[round(x,5) for v in V for x in v[13+t]]
        if shape:
            o['shape']={'fl':shape['fl'],'p':shape['p'],'n':shape['n'],'pi':[v['pi'] for v in V],'ni':[v.get('ni',0) for v in V]}
        if fl&0x3000==0x2000:
            el=s.u32(p+20); L=[]
            while s.u32(el):
                e2=s.u32(el); r=[]
                while s.u32(e2): r.append([s.u32(e2),round(s.f(e2+4),5)]); e2+=8
                L.append(r); el+=4
            o['env']={'l':L,'i':[v['m']//3 for v in V]}
        return o
    def tobj(s,t,ta):
        o={'src':s.u32(t+12),'rot':s.v3(t+16),'scl':s.v3(t+28),'tra':s.v3(t+40),'ws':s.u32(t+52),'wt':s.u32(t+56),'rs':s.u8(t+60),'rt':s.u8(t+61),'fl':s.u32(t+64),'bl':s.f(t+68),'mag':s.u32(t+72)}
        im,tl=s.u32(t+76),s.u32(t+80)
        o['im']=s.image(im,tl) if im else -1
        tv=s.u32(t+88)
        if tv: o['tev']={'b':list(s.d[tv:tv+16]),'k':list(s.d[tv+16:tv+20]),'t0':list(s.d[tv+20:tv+24]),'t1':list(s.d[tv+24:tv+28]),'act':s.u32(tv+28)}
        idd=s.u32(t+8)
        while ta and s.u32(ta+4)!=idd: ta=s.u32(ta)
        if ta:
            o['an']=s.aobj(s.u32(ta+8)); ni,nt=s.u16(ta+20),s.u16(ta+22); it,tt=s.u32(ta+12),s.u32(ta+16)
            tc=next((x for x in (o['an'] or {'tr':[]})['tr'] if x['t']==10),None)
            if ni or nt:
                ims=[s.u32(it+4*k) for k in range(ni)] or [im]; tls=[s.u32(tt+4*k) for k in range(nt)] or [tl]
                o['nt']=nt; o['tb']={}
                tm=next((x for x in (o['an'] or {'tr':[]})['tr'] if x['t']==1),None)
                fr=set()
                for x in (tm,tc):
                    if x: fr|={k[0] for k in x['k']}
                def at(tr,f,d):
                    r=d
                    for k in (tr['k'] if tr else []):
                        if k[0]<=f:r=int(k[2])
                    return r
                for f in fr:
                    a,b=at(tm,f,0),at(tc,f,0)
                    if a<len(ims) and ims[a]: o['tb']['%d,%d'%(a,b)]=s.image(ims[a],tls[min(b,len(tls)-1)])
        return o
    def dobj(s,d,ma,sa):
        m=s.u32(d+8); mt=s.u32(m+12); pe=s.u32(m+20); rm=s.u32(m+4)
        o={'rm':rm,'amb':list(s.d[mt:mt+4]),'dif':list(s.d[mt+4:mt+8]),'spc':list(s.d[mt+8:mt+12]),'al':round(s.f(mt+12),5),'shi':s.f(mt+16)}
        if pe:o['pe']=list(s.d[pe:pe+12])
        ta=0
        if ma: o['an']=s.aobj(s.u32(ma+4)); ta=s.u32(ma+8)
        o['tex']=[]; t=s.u32(m+8)
        while t: o['tex'].append(s.tobj(t,ta)); t=s.u32(t+4)
        o['mesh']=[]; p=s.u32(d+12); sh=s.u32(sa+4) if sa else 0
        while p:
            q=s.pobj(p)
            if sh: q['san']=s.aobj(s.u32(sh+4)); sh=s.u32(sh)
            o['mesh'].append(q); p=s.u32(p+4)
        return o
    def model(s,md,anim=0):   # a model description: joint, and lists of animations (anim: which of each is taken)
        first=lambda k:(s.u32(s.u32(md+k)+4*anim) if s.u32(md+k) else 0)
        return s.tree(s.u32(md),first(4),first(8),first(12))
    def tree(s,j0,a0=0,m0=0,h0=0):   # a joint with its joint, material and shape animations
        out=[]; addr={}
        def walk(j,a,m,sh,par):
            while j:
                me=len(out); fl=s.u32(j+4)
                o={'p':par,'fl':fl,'r':s.v3(j+20),'s':s.v3(j+32),'t':s.v3(j+44),'d':[]}; out.append(o); addr[j]=me
                ib=s.u32(j+56)
                if ib: o['ib']=[round(s.f(ib+4*k),6) for k in range(12)]
                if a: o['an']=s.aobj(s.u32(a+8))
                if not fl&0x5020:
                    d=s.u32(j+16); ma=s.u32(m+8) if m else 0; sa=s.u32(sh+8) if sh else 0
                    while d:
                        o['d'].append(s.dobj(d,ma,sa)); d=s.u32(d+4); ma=s.u32(ma) if ma else 0; sa=s.u32(sa) if sa else 0
                walk(s.u32(j+8),s.u32(a) if a else 0,s.u32(m) if m else 0,s.u32(sh) if sh else 0,me)
                j=s.u32(j+12); a=s.u32(a+4) if a else 0; m=s.u32(m+4) if m else 0; sh=s.u32(sh+4) if sh else 0
        walk(j0,a0,m0,h0,-1)
        for j in out:
            for d in j['d']:
                for q in d['mesh']:
                    if 'env' in q: q['env']['l']=[[[addr[a],w] for a,w in l] for l in q['env']['l']]
        return out
    def scene_names(s): return [n for n in s.roots if n.endswith('_scene_data')]
    def joint_names(s): return [n[:-6] for n in s.roots if n.endswith('_joint') and not n.endswith(('_matanim_joint','_shapeanim_joint'))]
    def list_names(s): return [n for n in s.roots if n.endswith(('_scene_models','_scemdls'))]
    def joint(s,name):   # "MenMainBack_Top": NAME_joint with its three animations
        g=lambda e:s.roots.get(name+e,0)
        if not g('_joint'): raise KeyError(name+'_joint is not in this file')
        return s.tree(g('_joint'),g('_animjoint'),g('_matanim_joint'),g('_shapeanim_joint'))
    def models_of(s,name,anim=0):   # a list of model descriptions (..._scene_models)
        ms=s.roots[name]; M=[]
        while s.u32(ms): M.append(s.model(s.u32(ms),anim)); ms+=4
        return M
    def at(s,where):   # "SYMBOL+0x48": the pointer kept there, for data tables such as the character select's
        n,_,o=where.partition('+'); return s.u32(s.roots[n]+int(o or '0',0))
    def scene(s,name=None,anim=0):
        r=s.roots[name or s.scene_names()[0]]; ms=s.u32(r); M=[]
        while s.u32(ms): M.append(s.model(s.u32(ms),anim)); ms+=4
        lp,ls=[],s.u32(r+8)
        while ls and s.u32(ls): lp.append(s.u32(s.u32(ls))); ls+=4
        fg=s.u32(r+12)
        return {**s.setting(s.u32(s.u32(r+4)),lp,s.u32(fg) if fg else 0),'models':M}
    def setting(s,c,lights,q):   # a camera, lights and fog, each by its description's offset
        cam={'proj':s.u16(c+6),'eye':s.v3(s.u32(c+24)+4),'at':s.v3(s.u32(c+28)+4),'near':s.f(c+40),'far':s.f(c+44),'p':[s.f(c+48+4*i) for i in range(4)],'vp':[struct.unpack_from('>h',s.d,c+8+2*i)[0] for i in range(4)]}
        L=[]
        for l in lights:
            while l:
                w=s.u32(l+16); it=s.u32(l+20); L.append({'fl':s.u16(l+8),'c':list(s.d[l+12:l+16]),'pos':s.v3(w+4) if w else None,'at':s.v3(it+4) if it else None}); l=s.u32(l+4)
        fog={'type':s.u32(q),'start':s.f(q+8),'end':s.f(q+12),'c':list(s.d[q+16:q+20])} if q else None
        return {'cam':cam,'lights':L,'fog':fog}
    def table(s,name,want):   # a menu's data table: {"camera": offset, "lights": [..], "fog": .., "models": {name: offset of its joint and three animations}}
        r=s.roots[name]; n=lambda v:int(str(v),0); at=lambda v:s.u32(r+n(v))
        o=s.setting(at(want.get('camera',0)),[at(v) for v in want.get('lights',[])],at(want['fog']) if 'fog' in want else 0)
        o['models']={k:s.tree(*[at(n(v)+4*i) for i in range(4)]) for k,v in want['models'].items()}
        return o
