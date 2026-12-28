#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes Online Play's words out of the disc's own letters: the main menu preview's list (128x104), the page's title (168x28)
and the "Lobby" plate label (176x30).

    python tools/melee_mockup/examples/online-play/letters.py <MnMaAll.usd> <mockup folder> [<header>]

<MnMaAll.usd> is the disc's with Slippi's src/port/slippi_sys/GameFiles/GALE01/MnMaAll.usd.diff applied. Writes list.png,
title.png and lobby.png there (letters from the disc: never committed). Only the U is drawn here: no list has one.
With a third argument it also writes the same words for the game (src/sourceport/game/include/mu_online_words.h): where each
letter is in the disc's pictures and where it goes, no pixel of the disc's; shim/mu_letters.c copies them as the game runs.
"""
import os
import sys
from collections import deque
import numpy as np
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
import hsd_inspect

if len(sys.argv) not in (3, 4): sys.exit(__doc__)
archive = next(c for c in vars(hsd_inspect).values() if isinstance(c, type))(sys.argv[1])
OUT = sys.argv[2]
SETS = {"list": ("MenMainConTop_Top", 22), "ta": ("MenMainPanel_Top", 85), "tb": ("MenMainPanel_Top", 84), "tc": ("MenMainPanel_Top", 82), "lab": ("MenMainCursor_Top", 3)}
sheets = {}


def picture(name):   # "list3": the fourth picture of the preview's lists
    k = name.rstrip("0123456789")
    p = sheets.setdefault(k, archive.anim_pictures(*SETS[k]))[int(name[len(k):])]
    return np.array(archive.decode(p), np.uint8).reshape(p["h"], p["w"], 4)


def comps(f,y0,y1,t=70):
    a=picture(f)[..., 0].astype(int); m=np.zeros_like(a,bool); m[y0:y1]=a[y0:y1]>t; seen=np.zeros_like(m); out=[]
    for x,y in sorted((x,y) for y,x in zip(*np.nonzero(m))):
        if seen[y,x]: continue
        q=deque([(y,x)]);seen[y,x]=1;k=np.zeros_like(m)
        while q:
            cy,cx=q.popleft();k[cy,cx]=1
            for dy in(-1,0,1):
                for dx in(-1,0,1):
                    ny,nx=cy+dy,cx+dx
                    if 0<=ny<m.shape[0] and 0<=nx<m.shape[1] and m[ny,nx] and not seen[ny,nx]: seen[ny,nx]=1;q.append((ny,nx))
        out.append(k)
    def key(k): return np.nonzero(k)[1].min()
    return a,sorted(out,key=key)
def glyph(f,y0,y1,idx,base):
    """letter = components idx; returns its pixels with the soft edge, and how far its top is above the baseline row"""
    a,c=comps(f,y0,y1); k=np.zeros_like(c[0])
    for i in idx:k|=c[i]
    others=np.zeros_like(k)
    for i,o in enumerate(c):
        if i not in idx: others|=o
    d=k.copy()
    for dy in(-1,0,1):
        for dx in(-1,0,1): d|=np.roll(np.roll(k,dy,0),dx,1)
    d&=~others; v=np.where(d,a,0); ys,xs=np.nonzero(v); 
    im=Image.fromarray(v[ys.min():ys.max()+1,xs.min():xs.max()+1].astype('uint8')); im.src=(f,int(xs.min()),int(ys.min())); return im,ys.min()-base, int(np.nonzero(k)[1].min()-xs.min())
def U(cap,w,st,sl):
    s=8; im=Image.new('L',(int((w+cap*sl+3)*s),int((cap+2)*s))); d=ImageDraw.Draw(im)
    up=Image.new('L',im.size); u=ImageDraw.Draw(up); H=cap*s; W=w*s; r=5.2*s*cap/14
    u.rounded_rectangle([0,-3*r,W,H],r,fill=255); u.rounded_rectangle([st*s,-3*r,W-st*s,H-3.1*s*cap/14],max(1,r-st*s*.62),fill=0)
    im=up.transform(im.size,Image.AFFINE,(1,sl,-cap*sl*s,0,1,-0*s),Image.BICUBIC); im=im.resize((im.width//s,im.height//s),Image.BOX); b=im.getbbox(); return im.crop(b),-(cap-1),0
G={}
r=lambda *a:glyph(*a)
G['r']=r('list0',84,102,[1],97); G['a']=r('list0',84,102,[2],97); G['T']=r('list0',84,102,[0],97)
G['n']=r('list0',84,102,[5],97); G['i']=r('list0',84,102,[3,4],97)
G['e']=r('list1',86,104,[3],99); G['m']=r('list1',86,104,[2],99); G['y']=r('list1',86,104,[8],99); G['t']=r('list1',86,104,[6],99)
G['D']=r('list3',85,99,[5],98); G['b']=r('list3',2,16,[3],14)
G['d']=r('list4',43,57,[4],56); G['s']=r('list4',0,18,[8],13); G['c']=r('list4',86,104,[3],99)
c=comps('tc5',0,28)[1]
G['P']=r('list10',66,84,[5],79); G['L']=r('list2',45,63,[0],58)
def area(a, dw, dh):   # each pixel the mean of what it covers, in 16 greys (mu_letters.c mu_lt_area(): the same sums)
    a = np.asarray(a).astype(int) // 17
    def one(a, d):
        n = a.shape[0]
        w = np.array([[max(0, min((i + 1) * n, (k + 1) * d) - max(i * n, k * d)) for k in range(n)] for i in range(d)])
        return w @ a
    n = a.shape[0] * a.shape[1]
    return (one(one(a, dh).T, dw).T + n // 2) // n * 17
def scaled(q,s):
    im,o,p=q; o=Image.fromarray(area(im,round(im.width*s),round(im.height*s)).astype("uint8")); o.src=im.src; o.raw=im; return o,-(o.height-1),0
# k: the title "Kikakusyo"'s, brought to the lists' height
tall=[i for i,k in enumerate(c) if np.nonzero(k)[0].min()<=2 and np.ptp(np.nonzero(k)[1])>8]
G['k']=scaled(r('tc5',0,28,[tall[1]],22),.612)
G['U']=U(13,11.6,4.2,.33)
PLACED = []   # (letter, picture, x, y) of the last line
def line(word,base,gap,x,W,H,G,sp=6):
    im=np.zeros((H,W),int); px=x; PLACED.clear()
    for n_,ch in enumerate(word):
        if ch==' ': px+=sp; continue
        g,o,p=G[ch]; a=np.array(g).astype(int); y=int(base+o); x0=int(px-p); PLACED.append((ch,g,x0,y))
        for yy in range(a.shape[0]):
            for xx in range(a.shape[1]):
                if 0<=y+yy<H and 0<=x0+xx<W: im[y+yy,x0+xx]=max(im[y+yy,x0+xx],a[yy,xx])
        px+=ADV(ch,a,p,(word+'  ')[n_+1])+gap
    return im
# gaps between letters' edges, measured in vanilla's lists (Training, Name Entry, Lottery, Rumble, Erase Data, Play)
PAIR={'Tr':-2,'Te':-1,'ry':-3,'ty':-2,'tr':-1,'Lo':3,'Pa':-1,'Pl':0,'ra':1,'re':1,'rt':1,'ct':1,'nk':1,'ke':0,'ob':1,'bb':1,'by':0,'Un':0,'Di':1,'ay':-1,'la':-1,'On':0,'nl':1,'li':-1}
def ADV(ch,a,p,nx): return a.shape[1]-2*p-1+PAIR.get(ch+nx,2)
lst=np.zeros((104,128),int); LIST=[]
for w,b in zip(('Unranked','Direct','Teams','Party','Lobby'),(13,35,56,78,99)):
    G['o']=r('list2',45,63,[1],58); lst=np.maximum(lst,line(w,b,0,1,128,104,G)); LIST+=PLACED
q=lambda im:Image.fromarray(((np.clip(im,0,255)+8)//17*17).astype('uint8'))   # I4: 16 greys
q(lst).save(os.path.join(OUT,"list.png"))
# the title
T={'O':r('tb3',0,28,[0],23),'n':r('ta16',0,28,[1],23),'l':r('ta20',0,28,[7],23),'i':r('ta20',0,28,[4,5],23),'e':r('ta20',0,28,[2],23),'P':r('tb0',0,28,[2],23),'a':r('ta15',0,28,[2],23),'y':r('ta9',0,28,[8],23)}
PAIR.update({'nl':0,'li':-4,'in':-1,'Pl':-1,'la':-2,'ne':1})   # the title's letters are larger, and lean further over the next
def width(w): 
    t=line(w,22,1,4,260,28,T,8); xs=np.nonzero(t.any(0))[0]; width.x0=int(xs.min()); return t[:,xs.min():xs.max()+1]
t=width('Online Play'); TITLE=list(PLACED); wide=W=t.shape[1]
if W>164: t=area(t,164,28); W=164
o=np.zeros((28,168),int); x=title_x=(168-W)//2; o[:,x:x+W]=t; q(o).save(os.path.join(OUT,"title.png"))
# the plate label
def cut(i,n):
    v=picture(f'lab{i}'); k=comps(f'lab{i}',0,30,110)[1]; m=k[n]; o=np.zeros_like(m)
    for j,q in enumerate(k):
        if j!=n:o|=q
    d=m.copy()
    for dy in range(-2,3):
        for dx in range(-2,3):
            if abs(dy)+abs(dx)<4: d|=np.roll(np.roll(m,dy,0),dx,1)
    xs=np.nonzero(m.any(0))[0]; g=v.copy(); g[~d|o]=0; return g,int(xs.min()),int(xs.max())
L=[cut(16,0),cut(16,1),cut(19,3),cut(19,3),cut(16,len(comps('lab16',0,30,110)[1])-1)]
gap=3; w=sum(x1-x0+1 for _,x0,x1 in L)+gap*4; x=(176-w)//2; o=np.zeros((30,176,4),np.uint8)
for g,x0,x1 in L:
    for sx in range(max(0,x0-3),min(176,x1+4)):
        dx=x+sx-x0; c=g[:,sx]; o[:,dx]=np.where(c[:,3:]>o[:,dx,3:],c,np.maximum(o[:,dx],c)*(o[:,dx,3:]>0)|c*(o[:,dx,3:]==0))
    x+=x1-x0+1+gap
Image.fromarray(o).save(os.path.join(OUT,"lobby.png"))


# ---- the header
def header(path):
    pics = []
    def pic(f):
        if f not in pics: pics.append(f)
        return pics.index(f)
    def runs(g, x, y, W, H):   # a letter's lit pixels as runs: from x, y of its picture, n long, to x, y
        f, sx, sy = g.src; a = np.array(g); out = []
        for r in range(a.shape[0]):
            on = np.r_[False, a[r] > 0, False]; e = np.flatnonzero(np.diff(on.astype(int)))
            for p, q in zip(e[::2], e[1::2]):
                p, q = int(max(p, -x)), int(min(q, W - x))
                if p < q and 0 <= y + r < H: out.append((pic(f), sx + p, sy + r, q - p, x + p, y + r))
        return out
    def table(name, rows): return "static const MuWordRun %s[] = {\n%s};\n" % (name, "".join("    " + " ".join("{ %d, %d, %d, %d, %d, %d }," % t for t in rows[i:i + 5]) + "\n" for i in range(0, len(rows), 5)))
    lst, k, u = [], None, None
    for ch, g, x, y in LIST:
        if hasattr(g, "raw"): k = (g, x, y)
        elif hasattr(g, "src"): lst += runs(g, x, y, 128, 104)
        else: u = (np.array(g), x, y)
    title = [q for ch, g, x, y in TITLE for q in runs(g, x - width.x0, y, wide, 28)]
    kr = runs(k[0].raw, 0, 0, 999, 999)
    def hash_(f):
        h = 2166136261
        for v in (picture(f)[..., 0] // 17).flatten().tolist(): h = (h ^ v) * 16777619 & 0xFFFFFFFF
        return h
    where = {"list": 0, "ta": 1, "tb": 2, "tc": 3}
    ua = (u[0].astype(int) + 8) // 17
    o = """/* Generated by tools/melee_mockup/examples/online-play/letters.py: don't edit. Online Play's words: where each letter is in
 * the disc's own pictures (which list, which picture, its hash) and where it goes. No pixel of the disc's is here; the U,
 * which no list has, is ours. */
#ifndef MU_ONLINE_WORDS_H
#define MU_ONLINE_WORDS_H
typedef struct MuWordRun { unsigned char pic, sx, sy, n, dx, dy; } MuWordRun;
"""
    o += "static const struct { unsigned char list, at; unsigned int hash; } mu_ow_pics[] = {\n" + "".join("    { %d, %s, 0x%08Xu }, /* %s */\n" % (where[f.rstrip("0123456789")], f[len(f.rstrip("0123456789")):], hash_(f), f) for f in pics) + "};\n"
    o += table("mu_ow_list", lst) + table("mu_ow_k", kr) + table("mu_ow_title", title)
    o += "enum { MU_OW_K_W = %d, MU_OW_K_H = %d, MU_OW_K_DW = %d, MU_OW_K_DH = %d, MU_OW_K_X = %d, MU_OW_K_Y = %d,\n       MU_OW_U_W = %d, MU_OW_U_H = %d, MU_OW_U_X = %d, MU_OW_U_Y = %d,\n       MU_OW_TITLE_W = %d, MU_OW_TITLE_DW = %d, MU_OW_TITLE_X = %d };\n" % (*k[0].raw.size, *k[0].size, k[1], k[2], ua.shape[1], ua.shape[0], u[1], u[2], wide, W, title_x)
    o += "static const char mu_ow_u[] =\n" + "".join('    "%s"\n' % "".join("%X" % v for v in r) for r in ua)[:-1] + ";\n#endif\n"
    open(path, "w", newline="\n").write(o)


if len(sys.argv) == 4: header(sys.argv[3])
