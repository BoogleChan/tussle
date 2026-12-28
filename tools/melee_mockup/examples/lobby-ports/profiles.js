// The lobby's profile maker (examples/lobby and mockups/profile-rumble, app.js, as agreed 2026-12-21), whole, opened over the
// character select: docs/lobby-ports-2026-12-23.md. Only the way in and out at the end is new.
"use strict";
const PROFILES=(()=>{
const D={scenes:null,w:null};
// Lobby menus built only from Tournament mode's own models (GmTou1p/2p/4p), counters and text. 60 ticks a second.
const RGB={w:[1,1,1,1],green:[70/255,220/255,70/255,1],grey:[170/255,170/255,170/255,1],gold:[1,203/255,75/255,1],dim:[.5,.5,.5,1]};
const PORT=[[1,.25,.25,1],[.35,.65,1,1],[1,.8,.1,1],[.27,.86,.4,1]];
const CH={falcon:0,dk:1,fox:2,gw:3,kirby:4,bowser:5,link:6,luigi:7,mario:8,marth:9,mewtwo:10,ness:11,peach:12,pika:13,ics:14,puff:15,samus:16,yoshi:17,zelda:18,falco:19,yl:20,doc:21,roy:22,pichu:23,ganon:24};
const EMB=[0,1,2,3,5,6,12,6,6,7,9,8,6,9,4,9,10,11,12,2,12,6,7,9,12];
const ME="You";
const L={name:"Friday Netplay",code:"K7M2QX",chat:[["Hal","who's next on room 1"],["Dee","me, then Jo"],["Cid","room 3 needs players"],["Gus","doubles after this"]],
 players:[["You","falcon",0],["Ann","fox",1],["Bob","marth",0],["Dee","falco",2],["Jo","sheik",0],["Kim","puff",0],["Lu","peach",1],["Eve","falco",1],["Fay","zelda",0],["Gus","puff",2],["Hal","fox",3],["Cid","marth",1],["Ivy","samus",0],["Ray","roy",0]].map(([n,c,k])=>({n,c:CH[c]===undefined?18:CH[c],k,col:{Bob:[255,95,168],Dee:[255,138,42],Kim:[154,92,255],Lu:[35,196,181],Eve:[240,240,245],Gus:[35,196,181],Hal:[255,138,42]}[n]||null})),
 rooms:[{n:"Room 1",r:"Stock 4  8:00",play:1,sim:1,mt:420,p:["Ann","Bob"],size:2,q:["Dee","Jo"]},{n:"Room 2",r:"Teams  Stock 4",tm:1,play:1,sim:1,mt:1100,p:["Eve","Fay","Gus","Hal"],size:4,q:["Ivy","Ray"]},{n:"Room 3",r:"Stock 4  8:00",play:0,p:["Cid",0,0,0],size:4}]};
const G={scr:"main",t:0,bz:0,page:1,cur:0,row:0,bg:0,xA:0,hdrT:0,hdr:"",ring:0,pul:10,btn:0,al:0,ar:0,tray:0,trayTo:0,tab:0,set:{p:16,mk:0,rl:0,chat:0,mu:4,name:L.name},focus:"btn",bi:0,win:0,room:0,rtop:0,pl:0,ptop:0,box:null,note:null,kb:null,code:"",port:0,ttl:60,door:[0,0,0,0],host:false,settings:false,lst:0};
const pl=n=>L.players.find(q=>q.n===n);
const icon=(q)=>q.c+q.k*30;
const LO={1:10,2:50,3:90},HI={1:39,2:78,3:119};
function bezel(){let b=G.bz,p=G.page;const cur=b<45?1:b<80?2:3;
 if(cur===p||(p===1&&b<=39)){if(b<LO[p])b++;else if(b>HI[p])b=b>HI[p]+1?b-1:LO[p];else b=b>=HI[p]?LO[p]:b+1}
 else if(cur<p){if(cur===1&&b<40)b=p===3?80:40;else if(cur===2&&p===3&&b<80)b=80;else b++}
 else{if(cur===3&&b>=90)b=89;else if(cur===3&&p===1&&b<=80)b=39;else if(cur===2&&b>=50)b=49;else if(cur===2&&b<=45)b=b>40?b-1:39;else b--;}
 G.bz=b}
const settled=()=>G.page===1?G.bz>=10&&G.bz<40:G.page===2?G.bz>=49&&G.bz<80:G.bz>=89;
function go(s,o){if(s==="main"&&!G.ms.length){homeGroup();G.focus="rows";G.gc=0}Object.assign(G,o||{});G.scr=s;G.t=0;G.cur=0;G.pul=10;G.btn=0;G.page={main:1,create:1,join:2,keys:2,lobby:2,port:3}[s];
 G.trayTo=s==="lobby"||s==="join"||s==="keys"?1:0;if(s!=="lobby"||G.tray>0&&G.last!==s)G.tray=0;G.last=s;G.hdrT=0;G.win=0;if(s==="port"){G.ttl=0;G.door=[0,0,0,0]}G.tab=0;setJump()}
// ---------------------------------------------------------------- drawing
let S1,S2,S3,S4;const m1=(i,o)=>HSD.draw(S1.models[i],o),m2=(i,o)=>HSD.draw(S2.models[i],o),m4=(i,o)=>HSD.draw(S4.models[i],o);
const T=(s,x,y,o)=>text(s,Object.assign({x,y},o));                                  // y = top of the 32-high glyph cell
const TC=(s,x,yc,sx,sy,o)=>text(s,Object.assign({x,y:yc-16*sy,sc:[sx,sy]},o));      // centred on yc
const TM=(s,x,y,sx,sy,o)=>TC(s,x,y+.9*sy,sx,sy,o);   // capitals centred on y
function header(s,o){if(G.hdrT<10||G.ms.length&&G.scr!=="keys")return;TC(s,124.5,58.5,(o&&o.sx)||.8,.789,Object.assign({bw:391,al:1,fit:1},o))}
function rowPlate(i,sel,o){o=o||{};const y=11.5-3.5*i,t=[o.x||0,y,null],s=o.s,hd=new Set(o.plain?["1,1"]:[]);if(!o.plain)m1(3,{f:0,t,show:1,jf:{1:sel&&G.al>0?1:0,2:sel&&G.ar>0?1:0}});
 m1(0,{f:sel?G.pul:0,t,hd});if(sel)m1(1,{f:G.ring,t})}
const LY=i=>35.7*i+113+13;
function option(i,name,val,sel,sx){rowPlate(i,sel);TC(name,123,LY(i)-2.6,sx||.598,.637,{fit:1,bw:196});TC(val,341.3,LY(i)-3.4,.598,.598,{fit:1,bw:130,al:1})}
function tabs(l,r){const f=Math.min(10,G.tab),dy=G.page===2?-2.45:0;TY=429-dy/PX;m4(6,{f,t:[null,dy,null],hd:new Set(["2,0","3,0"])});const M=S4.models[6],lx=wxInv(HSD.ev(M[1].an.tr[0].k,f)),rx=wxInv(HSD.ev(M[3].an.tr[0].k,f));
 if(l)hint(l,lx+144,1);if(r)hint(r,rx-150,0)}
// "X Button - Quit" as the disc's own picture sets it: a short dash
let TY=429;function hint(s,x,right){const[a,b]=s.split(" - "),o={sc:[.42,.56]},wa=SIS.width(a,o),wb=SIS.width(b,o);if(right)x-=wa+20+wb;TC(a,x,TY,.42,.56);rects(-1,[[x+wa+6.5,TY-.6,x+wa+13.5,TY+1.4]],RGB.w);TC(b,x+wa+20,TY,.42,.56)}
const ease=u=>1-(1-u)*(1-u),wxInv=x=>320+x/PX;
function nine(x0,y0,x1,y1,col,a){const t=S1.models[4][17].d[0].tex[0].im,cx=15.3,cy=10.2,u=.40625,v=.34375,xs=[x0,x0+cx,x1-cx,x1],ys=[y0,y0+cy,y1-cy,y1],U=[0,u,u,0],V=[1-0,1-v,1-v,1],q=[];
 // the picture holds the left and bottom lines; the other sides are it mirrored
 for(let i=0;i<3;i++)for(let j=0;j<3;j++)q.push([xs[i],ys[j],xs[i+1],ys[j+1],U[i],V[j],U[i+1],V[j+1]]);rects(t,q,[col[0],col[1],col[2],a||1],{rgb:1})}
function face(q,x,y,s,sel,o){m2(9,Object.assign({f:icon(q),t:[wx(x),wy(y),.2],s:[s,s*1.015,null],jf:{1:sel?G.xA+10:0,2:icon(q)}},o||{}))}
function window2(sel){m2(1,{f:sel,t:[null,null,.3]})}
function blue(lines){rects(D.w.blue,[[320-114.5,240-53,320+114.5,240+53]],[1,1,1,1],{rgb:1,z:.3});lines.forEach((l,i)=>TC(l,212,240+(i-(lines.length-1)/2)*26,.6,.62,{bw:216,al:1,fit:1,z:.35}))}
// ---- the tray (GmTou2p model 4), any grid
function tray(f,cx,w,y0,h,grid){const ty=-42+30.4*Math.min(1,f/5);const yy=(y0||0)+ty+11.6;
 m2(4,{f:grid?16:5,hide:new Set(grid?[]:[6]),jt:{1:[cx,yy,null],2:[-w/2,-h,null],3:[-w/2,0,null],4:[w/2,-h,null],5:[w/2,0,null],6:grid?[0,grid.y,null]:null},js:grid?{6:[grid.w/29,grid.h/21,1]}:{},rep:grid?{6:[grid.c,grid.r]}:null});return yy}
const KB=["ABCDEFGHIJKLM","NOPQRSTUVWXYZ","abcdefghijklm","nopqrstuvwxyz","0123456789.?!","'-&():/ "].map(s=>s.split(""));
const CD=["ABCDEFGH","JKLMNPQR","STUVWXYZ","23456789"].map(s=>s.split(""));
const cellAt=(k,c,r)=>[k.cx+(-k.w/2+k.w*(c+.5)/k.cols),k.top-k.h*(r+.5)/k.rows];
function keyboard(k){tray(G.tray,0,48.6,5.2,24);if(G.tray<5)return;
 const top=4.2,W=46.4,cols=k.g[0].length,rows=k.g.length,ch=k.code?3.7:2.62,H=rows*ch;Object.assign(k,{cx:0,w:W,top,h:H,cols,rows});
 grid(0,top-H/2,W,H,cols,rows);const by=top-H-2.1;k.by=by;grid(0,by,W,2.6,3,1);
 for(let r=0;r<rows;r++)for(let c=0;c<cols;c++){const s=k.g[r][c];if(!s)continue;const[x,y]=cellAt(k,c,r),z=k.code?.8:.6;TC(s,wxInv(x)-30,240-y/PX,z,z,{bw:60,al:1,col:k.r===r&&k.c===c?RGB.w:[.86,.86,.86,1]})}
 k.b.forEach((s,i)=>TC(s,wxInv(-W/2+W*(i+.5)/3)-70,240-by/PX,.56,.6,{bw:140,al:1}));
 let x,y,w,h;if(k.r<rows){[x,y]=cellAt(k,k.c,k.r);w=W/cols;h=ch}else{x=-W/2+W*(k.c+.5)/3;y=by;w=W/3;h=2.6}cursor(x,y,w,h)}
function grid(x,y,w,h,c,r){const t=S2.models[4][6].d[0].tex[0].im,q=[];const X=wxInv(x-w/2),Y=240-(y+h/2)/PX,cw=w/PX/c,ch=h/PX/r;const col=[.7,.7,.7,1];
 // the grid's own look: 1.4-px rules in its grey, one picture per cell
 const l=1.35;for(let i=0;i<=c;i++)q.push([X+i*cw-l/2,Y-l/2,X+i*cw+l/2,Y+r*ch+l/2]);for(let j=0;j<=r;j++)q.push([X-l/2,Y+j*ch-l/2,X+c*cw+l/2,Y+j*ch+l/2]);rects(-1,q,[.7,.7,.7,.62],{z:.1})}
function cursor(x,y,w,h){ // GmTou2p model 6, its rounded box resized without stretching its line
 const m=S2.models[6][0].d[0],k=G.xA,b=k<=5?k/5:1,col=[1-.42*b,.8-.28*b,0,1],t=m.tex[0].im,X0=wxInv(x-w/2)-1,X1=wxInv(x+w/2)+1,Y0=240-(y+h/2)/PX-1,Y1=240-(y-h/2)/PX+1,c=Math.min(12,(Y1-Y0)/2),xs=[X0,X0+c,X1-c,X1],ys=[Y0,Y0+c,Y1-c,Y1],U=[0,1,1,0],V=[1,0,0,1],q=[];
 for(let i=0;i<3;i++)for(let j=0;j<3;j++)q.push([xs[i],ys[j],xs[i+1],ys[j+1],U[i],V[j],U[i+1],V[j+1]]);rects(t,q,col,{rgb:1,z:.25})}
// ---- Melee's own parts at any size: the meshes are widened between their end caps, so lines, corners and material
// ---- animation stay the disc's
const PLATE=new Map();
function plate(x0,yc,w,s,sel,val){const W=w*PX/s,k=W.toFixed(2)+"|"+(val?val.map(v=>v.toFixed(1)):"");let m=PLATE.get(k);
 if(!m){const src=S1.models[0],h=W/2;m=src.map((j,i)=>i!==1?j:Object.assign({},j,{d:j.d.map((d,di)=>Object.assign({},d,{mesh:d.mesh.map(g=>{const p=g.pos.slice();for(let q=0;q<p.length;q+=3){const x=p[q];if(di===0)p[q]=x<0?x+21-h:x-21+h;else if(val){const a=-h+val[0]*PX/s,b=-h+val[1]*PX/s;p[q]=x<3?a+(x-1.55)*Math.min(1,(b-a)/4):x>13?b+(x-15.35)*Math.min(1,(b-a)/4):(a+b)/2}}
   const c=Object.assign({},g,{pos:p});delete c.id;return c})}))}));PLATE.set(k,m)}
 const t=[wx(x0+w/2),wy(yc),.1],S=[s,s,1];HSD.draw(m,{f:sel?G.pul:0,t,s:S,hd:new Set(val?[]:["1,1"])});if(sel)HSD.draw(S1.models[1],{f:G.ring,t:[wx(x0+w)-21*s,wy(yc),.1],s:S})}
// the tray's window, any rectangle; it opens from its middle as the name page's panel does (9 frames)
function win(x0,y0,x1,y1,title,right,cnt){const u=Math.min(1,(cnt===undefined?G.win:cnt)/9),yc=(y0+y1)/2,h=((y1-y0)/2-8.2)*Math.max(.02,u),w=(x1-x0)*PX/2-.8;
 m2(4,{f:5,hide:new Set([6]),jt:{1:[wx((x0+x1)/2),wy(yc),0],2:[-w,-h*PX,null],3:[-w,h*PX,null],4:[w,-h*PX,null],5:[w,h*PX,null]},tint:[.9,1.06,1.14,1]});if(u<1)return false;
 TC(title,x0+12,y0+12,.42,.46,{col:[.8,.8,.84,1]});if(right)TC(right,x1-72,y0+12,.42,.46,{bw:60,al:2,col:[.8,.8,.84,1]});rects(-1,[[x0+10,y0+21,x1-10,y0+22.2]],[.6,.6,.64,.8]);return true}
function nineT(t,x0,y0,x1,y1,c,u,col){const xs=[x0,x0+c,x1-c,x1],ys=[y0,y0+c,y1-c,y1],U=[0,u,u,0],V=[1,1-u,1-u,1],q=[];for(let i=0;i<3;i++)for(let j=0;j<3;j++)q.push([xs[i],ys[j],xs[i+1],ys[j+1],U[i],V[j],U[i+1],V[j+1]]);rects(t,q,col,{rgb:1})}
const inRoom=n=>L.rooms.find(r=>r.p.includes(n)||(r.q||[]).includes(n));
const LX0=54,LX1=399,RX0=406,RX1=586;
function buttons(){const on=G.focus==="btn",B=[["Create room",0],["Lobby settings",1],["Code",2]],W=G.host?[104,120,115]:[128,0,115];let x=LX0;
 for(const[n,i]of B){if(i===1&&!G.host)continue;const w=W[i],sel=on&&G.bi===i;if(i===2){plate(x,100,w,.8,sel,[42,88]);TM(n,x+13,100,.4,.48,{bw:27,fit:1});TM(L.code,x+44,100,.4,.46,{bw:42,al:1,fit:1})}
  else{plate(x,100,w,.8,sel);TM(n,x+13,100,.4,.48,{bw:w-40,fit:1})}x+=w+3}}
// two sides clash as attacks do in the game: drawn back, in, the clank with both frozen and shaking (hitlag), then a
// slide back that friction stops. x: how far in, sh: the shake, f: the clank's own frame
const CLT=120;function clashAt(t){const k=t%CLT,IN=13;let x=0,sh=0;if(k<4)x=-2*smooth(0,4,k);else if(k<9)x=-2+(IN+2)*Math.pow((k-4)/5,1.7);else if(k<14){x=IN;sh=(k&1?1:-1)*1.2*(1-(k-9)/7)}else if(k<38){const u=1-(k-14)/24;x=IN*u*u*u}return{x,sh,f:k-9}}
// effect 0x41C (EfCoData generator 0x5D): one picture turning .131 a frame, half size 3 to 4.47 units over 12 frames, a new
// picture every 2. The user: smaller and quieter than the game's, so once and see-through
const CU=4.3,CA=.62;function clank(x,y,f){if(f<0||f>11)return;const t=pict("k",0,f>>1);if(t<0)return;const s=(3+f*.1333)*CU,a=-f*.1309,C=Math.cos(a)*s,S=Math.sin(a)*s,q=(u,v)=>[wx(x+u*C-v*S),wy(y+u*S+v*C),0,(u+1)/2,(v+1)/2],A=q(-1,-1),B=q(1,-1),E=q(1,1),F=q(-1,1),V=[...A,...B,...E,...A,...E,...F];HSD.quads(t,V,[1,1,1,CA],{rgb:1})}
// a player's colour: Team Battle, their team's and nothing else (left side red, right side blue); otherwise their profile's
// own, and without one their port's. A dark one is lightened to be read, as the shield's is
function nameCol(r,p,q){if(r.tm)return PORT[p<r.size/2?0:1];const m=gm(q.n),f=m&&prof(m),c=f?f.col:q.col;if(!c)return PORT[p%4];const v=f3(c),l=Math.max(...v);return[...(l<.63?v.map(x=>l<.02?.63:x*.63/l):v),1]}
// the part of a room left for its players (the waiting line keeps 66 px at the left), and there the result's places: D the
// inner portraits' distance from the middle, g between partners, v the word's size
const QW=66;function space(r,full){const q=(r.q||[]).length>0&&!full&&!(r.res&&r.res.t<212),x0=LX0+9,x1=LX1-9,h=r.size/2,a=q?x0+9+QW+3:x0+6,b=x1-6,mid=(x0+x1)/2+8,H=(b-a)/2,need=75+(h-1)*46+21,cx=q?Math.max(mid,a+57+(h-1)*46):mid,w=Math.min(cx-a,b-cx),g=h>1&&need>w?43:46,D=Math.min(75,w-21-(h-1)*g);return{cx,D,g,v:Math.min(.345,(D-23)*2/285)}}
// ---- a match's result, from Tournament mode: its Victory (GmTou3p model 0, the first of its three animations, 0-19) with
// the winner's emblem coming in on it (joint 1's own size, 6 to 2, white at frame 10), and the door's Out sign (110-130)
const RES=242;function resultAt(t,D){let x,sh=0;if(t<8){x=13;sh=(t&1?1:-1)*2*(1-t/9)}else if(t<204)x=34-D+(D-21)*Math.pow(1-Math.min(1,(t-8)/20),3);else x=(34-D)*(1-smooth(204,240,t));return{x,sh,f:t}}
const faceA=(R,lost)=>!R.swap?1:lost?R.t<210?1-smooth(196,209,R.t):smooth(211,230,R.t):1;
const winners=r=>{const h=r.size/2;return(r.res.w?r.p.slice(h):r.p.slice(0,h)).filter(n=>n).map(nm).join(" & ")};
function clipBox(a,b,x,y){if(a===undefined){gl.disable(gl.SCISSOR_TEST);return}const k=gl.canvas.width/640;gl.enable(gl.SCISSOR_TEST);gl.scissor(Math.round(a*k),Math.round((480-y)*k),Math.round((x-a)*k),Math.round((y-b)*k))}
const outA=t=>1-smooth(196,212,t);
// an emblem fitted into w x h around x, y (k: that much bigger), from its own outline
const EB={};function emblemFit(c,x,y,w,h,k,q,a){const i=EMB[c]+1,d=S4.models[10][i].d[0];let b=EB[i];if(!b){b=[1e9,1e9,-1e9,-1e9];for(const g of d.mesh)for(let p=0;p<g.pos.length;p+=3){b[0]=Math.min(b[0],g.pos[p]);b[1]=Math.min(b[1],g.pos[p+1]);b[2]=Math.max(b[2],g.pos[p]);b[3]=Math.max(b[3],g.pos[p+1])}EB[i]=b}
 const s=Math.min(w*PX/(b[2]-b[0]),h*PX/(b[3]-b[1]))*k,m=Math.max(1,d.dif[0]);HSD.draw(S4.models[10],{f:0,t:[wx(x)-(b[0]+b[2])/2*s,wy(y)-(b[1]+b[3])/2*s,0],s:[s,s,1],tint:[q[0]*255/m,q[1]*255/m,q[2]*255/m,a],hide:new Set([...Array(13).keys()].map(n=>n+1).filter(n=>n!==i))})}
function resultBack(r,R,cx,y,P){const t=R.t-14;if(t<0)return;const f=Math.min(19,t),X=HSD.pose(S3.models[0],{f}).X[1],sc=Math.hypot(X[0],X[1],X[2]),h=r.size/2,d=R.w?1:-1;
 // joint 1's size brings it in (6 to 2 over 10 frames); it settles inside the room's box, one behind each winner; its colour
 // gold, white, gold
 const x3=smooth(204,240,R.t),k=1+(Math.max(2,sc)-2)/4*1.4,g=f<10?.7+.3*smooth(0,10,f):1-.3*smooth(10,19,f),b=f<10?smooth(0,10,f):1-smooth(10,19,f),a=(f<10?.95*smooth(0,9,f):.95-.25*smooth(10,19,f))*outA(R.t);
 clipBox(LX0+13,y+25,LX1-13,y+80);for(let i=0;i<h;i++){const q=pl(r.p[(R.w?h:0)+i]);if(!q)continue;const o=R.w?i:h-1-i,D=P.D+o*P.g;emblemFit(q.c,cx+d*(D+(baseOf(r)+46*o-D)*x3),y+52.5,h>1?60:74,51,k,[1,g,b],a)}clipBox()}
function victory(cx,y,R,VS_){const t=R-14;if(t<0)return;const f=Math.min(19,t),z=11*VS_,k=(106-z)/106,s=VS_*k;HSD.setFog(false);HSD.draw(S3.models[0],{f,t:[wx(cx)*k,wy(y)*k-2.5*s,0],s:[s,s,VS_],tint:[1,1,1,outA(R)]});HSD.setFog(true)}
let OS=null;function outSign(x,y,t,al,by){if(t<20)return;const f=Math.min(130,90+t),m=S4.models[12];if(!OS){const X=HSD.pose(m,{f:130}).X[13],hd=new Set();m.forEach((j,i)=>{if(i!==13)j.d.forEach((d,k)=>hd.add(i+","+k))});OS={X,hd}}const s=.47;clipBox(LX0+11,by+24,LX1-11,by+83);HSD.setFog(false);HSD.draw(m,{f,t:[wx(x)-OS.X[12]*s,wy(y)-OS.X[13]*s,0],s:[s,s,s],hd:OS.hd,tint:[1,1,1,al*outA(t)]});HSD.setFog(true);clipBox()}
// the sample rooms play on: a match ends on a clash, the result shows, the loser goes to the end of the line (Winner
// stays), the next one comes in, and they start again
// what a room says, and how far apart its sides stand (34 while it plays, 23 while it waits): both change gradually
const label=r=>r.res&&r.res.t>24&&r.res.t<206?winners(r)+(r.size>2?" win":" wins"):r.play?"Playing":"Waiting",baseOf=r=>23+11*smooth(0,1,r.hu===undefined?r.play?1:0:r.hu);
const WINS=[0,1,1,0,1,0,0];function playRooms(){if(G.scr!=="lobby"||!settled())return;const N_=L.rooms.length;G.room=Math.max(0,Math.min(G.room,N_-1));G.rtop=Math.max(0,Math.min(G.rtop,N_-2));if(!N_&&G.focus==="rooms")G.focus="btn";L.rooms.forEach((r,ix)=>{const tc=space(r).cx;r.cx=r.cx===undefined||Math.abs(tc-r.cx)<.3?tc:r.cx+(tc-r.cx)*.15;const hu=r.play?1:0;r.hu=r.hu===undefined?hu:r.hu+Math.max(-1/20,Math.min(1/20,hu-r.hu));const lb=label(r);if(!r.ls)r.ls=[lb,"",1];else if(r.ls[0]!==lb)r.ls=[lb,r.ls[0],0];else if(r.ls[2]<1)r.ls[2]=Math.min(1,r.ls[2]+1/18);const ck=((G.tk||0)+ix*60)%CLT;if(r.res)r.arm=0;else if(r.arm===undefined)r.arm=r.play;else if(ck>=40)r.arm=r.play;if(!r.sim)return;const full=r.p.slice(0,r.size).every(n=>n&&pl(n));
 if(r.res){const R=r.res;R.t++;if(!full){r.res=null;r.play=0;return}if(R.t===206)r.play=0;if(R.t===210&&R.swap){const h=r.size/2;for(let i=0;i<h;i++){const j=(R.w?0:h)+i;r.q.push(r.p[j]);r.p[j]=r.q.shift()}}if(R.t>=RES){r.res=null;r.play=0;r.mt=150}return}
 r.mt--;if(r.play){if(!full){r.play=0;r.mt=150}else if(r.mt<=0&&r.arm&&clashAt((G.tk||0)+ix*60).f===0){r.wn=(r.wn||0)+1;r.res={t:0,w:WINS[(r.wn+ix*2)%7],swap:(r.q||[]).filter(n=>pl(n)).length>=r.size/2?1:0}}}else if(r.mt<=0&&full){r.play=1;r.mt=780+ix*330}})}
function roomBox(r,y,sel){const x0=LX0+9,x1=LX1-9,SP=space(r,!!r.res),cx=r.cx||space(r).cx,qa=r.res?Math.max(1-smooth(0,14,r.res.t),smooth(222,240,r.res.t)):1,t=S4.models[12][15].d[0].tex[0].im;
 // the door's colours: its red body while the room plays, its CPU grey while it waits
 const hu=r.hu===undefined?r.play:r.hu,mx=(a,b)=>b+(a-b)*hu;rects(-1,[[x0+3,y+12,x1-3,y+81]],[mx(.8,.4),mx(0,.4),mx(0,.4),mx(.3,.22)]);nineT(t,x0,y+9,x1,y+84,4.9,.6,sel?[1,.8,.1,1]:[mx(1,.6),mx(.12,.6),mx(.12,.6),1]);
 rects(-1,[[x0-1,y,x1+1,y+24]],[.07,.06,.09,.96]);plate(x0-3,y+12,x1-x0+6,.74,sel,[x1-x0-127,x1-x0-28]);TM(r.n,x0+12,y+12,.46,.5,{bw:86,fit:1});const ls=r.ls||[label(r),"",1],lw=(w,a)=>{if(!w||a<=0)return;const won=/ wins?$/.test(w),c=won?RGB.gold:w==="Playing"?RGB.green:RGB.grey;TC(w,x0+(won?92:104),y+12.4,.4,.44,{bw:won?100:90,fit:1,col:[c[0],c[1],c[2],a]})};lw(ls[1],1-smooth(0,.5,ls[2]));lw(ls[0],smooth(.5,1,ls[2]));TM(r.r,x1-126,y+12,.42,.46,{bw:91,al:1,fit:1});
 const R=r.res,cl=R?resultAt(R.t,SP.D):r.arm?clashAt((G.tk||0)+L.rooms.indexOf(r)*60):null;if(R)resultBack(r,R,cx,y,SP);const base=baseOf(r),n=r.size,half=n/2,gap=46+(R?(SP.g-46)*smooth(8,20,R.t)*(1-smooth(204,240,R.t)):0);for(let p=0;p<n;p++){const left=p<half,k=left?half-1-p:p-half,sd=left?-1:1,X=cx+sd*(base+gap*k-(cl?cl.x:0))+(cl?cl.sh*sd:0),Y=y+44,q=r.p[p]&&pl(r.p[p]);
  if(q){const NC=nameCol(r,p,q),lost=R&&(left?0:1)!==R.w,gone=lost&&R.swap&&R.t>=210,dk=lost&&!gone?smooth(20,30,R.t)*(1-smooth(204,236,R.t)):0,al=R?faceA(R,lost):1,Yf=Y+(lost?2*dk:0);face(q,X,Yf,.62,false,{tint:[1-.62*dk,1-.62*dk,1-.6*dk,al]});if(lost&&!gone)outSign(X,Yf,R.t,al,y);TC(nm(q.n),X-22,y+70,.4,.46,{bw:44,al:1,fit:1,col:lost&&dk>0?NC.map((v,i)=>i<3?v*(1-.4*dk):al):[NC[0],NC[1],NC[2],al]})}else{m2(9,{f:0,t:[wx(X),wy(Y),.2],s:[.62,.63,null],hd:new Set(["2,0","2,1","2,2"])});TC("Join",X-20,Y,.42,.46,{bw:40,al:1,col:RGB.grey});TC("Open",X-22,y+70,.4,.46,{bw:44,al:1,col:RGB.dim})}}
 if(cl)clank(cx,y+44,cl.f);if(R)victory(cx,y+44,R.t,SP.v);
 const Q=r.q||[],st=Q.length>1?Math.min(20,(QW-20)/(Q.length-1)):0;Q.forEach((m,i)=>{const X=x0+20+i*st;if(qa<=0)return;if(PB)stock(pl(m).c,pl(m).k,X-9,y+64,18,qa);else m2(8,{f:icon(pl(m)),t:[wx(X),wy(y+64),.15],s:[.55,.55,1]})});if(Q.length&&qa>0)TC(Q.length+" waiting",x0+9,y+48,.34,.4,{col:[RGB.grey[0],RGB.grey[1],RGB.grey[2],qa]})}
function lobby(){if(G.set.mu&&!G.ms.length)TC("Music: "+SONGS[G.set.mu],120,80.2,.32,.36,{bw:400,al:1,col:RGB.grey});buttons();const N=L.rooms.length,V=2,A=win(LX0,118,LX1,313,"ROOMS",N>V?(G.rtop+1)+"-"+Math.min(N,G.rtop+V)+" of "+N:""),C=G.set.chat!==1&&win(RX0,253,RX1,409,"CHAT");
 if(A)for(let k=0;k<V&&k+G.rtop<N;k++)roomBox(L.rooms[k+G.rtop],142+k*85,G.focus==="rooms"&&G.room===k+G.rtop);
 groupWin();playersWin();
 if(C){{const S={sc:[.38,.44]},R=[];for(const[n0,t]of L.chat){let n=nm(n0),w=RX1-RX0-26,x=SIS.width(n+" ",S)+2,line="",first=1;for(const q of t.split(" ")){const z=line?line+" "+q:q;if(x+SIS.width(z,S)>w&&line){R.push([first?n:"",line,x]);first=0;x=8;line=q}else line=z}R.push([first?n:"",line,x])}
   R.slice(-7).forEach(([n,t,x],i)=>{const y=285+i*15.4;if(n)TC(n,RX0+13,y,.38,.44,{col:n===nm(ME)?RGB.gold:RGB.green});TC(t,RX0+13+x,y,.38,.44,{bw:RX1-RX0-22-x,fit:1})});rects(-1,[[RX0+10,391,RX1-10,391.9]],[.6,.6,.64,.6]);TC("D-pad: quick chat",RX0+13,399,.34,.4,{col:RGB.grey})}}}
// four hints in the teal bars' own frame, sliding in from the sides in their 10 frames
function bars(a){const n=a.length,o={sc:[.4,.5]},N=a.map(([b,s])=>SIS.width(b,o)+SIS.width(s,o)+34),x_=G.scr==="keys"?74:LX0+10,W=640-2*x_-6*(n-1),q=Math.min((W-N.reduce((p,v)=>p+v,0))/n,200),e=1-ease(Math.min(1,G.tab/10)),t=S4.models[6][1].d[0].tex[0].im;let x0=x_+(W-N.reduce((p,v)=>p+v+q,0))/2;a.forEach(([b,s],i)=>{const w=N[i]+q,x=x0,k=Math.min(1,(w-26)/(N[i]-16));x0+=w+6;nineT(t,x,411,x+w,431,8,.875,[.2,.7,.9,1]);const c=.4*k,A=SIS.width(b,{sc:[c,.5]}),S=SIS.width(s,{sc:[c,.5]}),X=x+(w-A-18*k-S)/2;TC(b,X,421.45,c,.5);rects(-1,[[X+A+5.5*k,420.1,X+A+12.5*k,421.9]],RGB.w);TC(s,X+A+18*k,421.45,c,.5)})}
function button(m,a,b,x,y,s,sel){const f=sel?G.btn:0,hide=new Set();for(let i=1;i<m.length;i++)if(i!==a&&i!==b)hide.add(i);HSD.draw(m,{f:0,hide,s:[s,s,1],t:[0,0,.2],jt:{[a]:[x/s,y/s,null]},jf:{[a]:f}})}
// ---- doors (GmTou4p models 12, 9, 4, 8, 10)
const ST={open:[0,30],drop:[50,59],by:[60,70],out:[110,130]};
function doors(){const r=G.pr,Q=(r.q||[]),dy=Q.length?0:2.5;if(Q.length)queue(r);for(let i=0;i<4;i++){const x=-19.5+13*i,d=G.dst[i],f=d.f,out=d.s==="out",ci=out?4:i,c={"1,0":ci,"2,0":ci,"5,0":ci};
 m4(12,{f,t:[x,dy-2.5,null],df:c,hide:new Set(out?[14]:[13])});if(d.s==="open"&&f<22)continue;
 if(!out)m4(9,{f:i,t:[x+.3,10.1+dy,.1]});else{TC("Closed",wxInv(x)-40,wY(-8.7+dy),.44,.5,{bw:80,al:1,col:RGB.grey})}
 const ny=wY(-.45+dy);if(d.q){m4(10,{f:0,t:[x+4.5,3+dy,-.1],hide:new Set([...Array(13).keys()].map(k=>k+1).filter(k=>k!==EMB[d.q.c]+1))});m4(4,{f:icon(d.q),t:[x-2.8,4.3+dy,.1],jf:{1:0}});TC(nm(d.q.n),wxInv(x)-36,ny,.5,.72,{bw:76,al:1,fit:1})}
 if(!d.q&&!out){const on=G.port===i&&mine(picker());if(on)m4(8,{f:G.spin,t:[x,dy-2.5,null]});TC(on&&G.need.length>1?nm(picker()):"Open",wxInv(x)-36,ny,.5,.72,{bw:76,al:1,fit:1,col:on&&G.need.length>1?picker()===ME?RGB.gold:PORT[1]:RGB.grey})}}}
// the row of players along the top (GmTou4p models 1 and 3): who plays now in the inner frame, who waits after them
function queue(r){const now=r.p.filter(x=>x),all=now.concat(r.q||[]);m4(1,{f:0,jf:{3:all.length,6:now.length}});all.forEach((n,i)=>{const x=6*i-21.5;m4(3,{f:icon(pl(n)),t:[x,17,.01],s:[1,1,1]});TC(n,wxInv(x)-26,wY(15.2)+4,.35,.42,{bw:52,al:1,fit:1})})}
const wY=y=>240-y/PX;
function background(){m1(5,{f:G.bg})}
function frame(){const s=G.scr,hide=new Set([15,16]);hide.add(14);if(s==="lobby"||G.ms.length&&top_().k==="connect")hide.add(6);
 const plate=(s==="join"&&!(G.ms.length&&top_().k==="connect")||s==="keys");if(!plate)hide.add(17);
 m1(4,{f:G.bz,hide,hd:new Set(["17,1"]),jt:plate?{17:[0,10,null]}:null,js:plate?{17:[s==="join"?2.2:3.2,1.12,1]}:null})}
function draw(){gl.viewport(0,0,c.width,c.height);gl.clearColor(0,0,0,1);gl.clear(gl.COLOR_BUFFER_BIT);HSD.scene(S1);HSD.setFog(true);background();frame();const s=G.scr,ok=settled();
 const cn=G.ms.length&&top_().k==="connect";if(ok){if(s==="main"){const n=G.t;rowPlate(0,G.focus!=="group"&&G.cur===0,{plain:1});TC("Create lobby",123,LY(0)-2.6,.598,.637);if(n>3){rowPlate(1,G.focus!=="group"&&G.cur===1,{plain:1});TC("Join lobby",123,LY(1)-2.6,.598,.637)}
   groupWin(108,532,212);const gm_=G.group[G.gc],on=G.focus==="group";TC(on?gm_?gm_.n===ME?"Your profile: name, character and colour.":nm(gm_.n)+" plays on controller "+gm_.ctl+" as your guest.":"Add a player on this PC before you go in.":["Make a lobby and share its code.","Enter a lobby with its code."][G.cur],0,350,.62,.66,{bw:640,al:1,fit:1,col:RGB.grey});if(G.note)header(G.note.s);else header("Play in a lobby.")}
  if(s==="create"&&!cn){const R=[["Lobby name",G.set.name],["Players",String(G.set.p)],["Rooms made by",["Everyone","Owner"][G.set.mk]],["Rules set by",["Room owner","Anyone in it"][G.set.rl]],["Chat",["On","Off"][G.set.chat]],["Lobby music",SONGS[G.set.mu]]];
   R.forEach((r,i)=>{if(G.t>i*4)option(i,r[0],r[1],G.cur===i)});if(G.t>20){const M=S1.models[2],b=(j,k,q)=>{const f=G.cur===q?G.btn:0;return f};HSD.draw(M,{f:0,hide:new Set([7]),jf:{5:b(0,0,6),1:b(0,0,7)},jt:{1:[-5,null,null]}})}
   header(G.settings?"Change the lobby's rules.":"Set the lobby's rules.")}
  if(s==="join"&&!cn){header("Enter the lobby code.");const k=G.kb;for(let i=0;i<6;i++){const x=320+(i-2.5)*42;const ch=k.v[i]||"";if(ch)TC(ch,x-30,138,.85,1.35,{bw:60,al:1});else rects(-1,[[x-13,158,x+13,160]],i===k.v.length&&G.xA<6?RGB.gold:[.5,.5,.5,1])}keyboard(k)}
  if(s==="keys"){const k=G.kb;header(k.say);TC(k.v,0,138,.7,1.15,{x:120,bw:400,al:1,fit:1});const w=Math.min(400,SIS.width(k.v,{sc:[.7,1.15]}));if(G.xA<6)rects(-1,[[322+w/2,122,324+w/2,156]],RGB.gold);keyboard(k)}
  if(s==="lobby"){const q=G.box&&G.box.kind==="ask";if(q)header(G.box.h);else if(G.note)header(G.note.s);else if(G.hdrT>=10){header(G.set.name)}
   lobby()}
  if(s==="port"){rects(D.w[G.pr.fresh?"NEW ROOM":"ENTER ROOM"],titleRect(),[1,1,1,1],{rgb:1});doors();if(G.need.length>1&&G.tab>12)TC(picker()?mine(picker())?(picker()===ME?"Choose your port.":nm(picker())+", choose your port."):"Waiting for "+nm(picker())+".":"Everyone has a port.",0,392,.6,.64,{bw:640,al:1,col:picker()===ME?RGB.gold:RGB.w})}}
 if((s==="lobby"||s==="create"||s==="join"||s==="main")&&G.ms.length&&ok)drawModal();else if(s==="main"){if(ok)bars(G.box&&G.box.kind==="ask"?[["A","Choose"],["B","Back"]]:hintsMain())}else if(s==="lobby"){if(ok)bars(G.box&&G.box.kind==="ask"?[["A","Choose"],["B","Back"]]:hintsNow())}else tabs(...({main:["B Button - Back","A Button - Select"],create:["B Button - Back",G.settings?"START - Save":"START - Create"],join:["B Button - Delete","START - Join"],keys:["B Button - Delete","START - Done"],lobby:["B Button - Leave","X Button - Chat"],port:[G.got&&G.got.length?"B Button - Give back":"B Button - Back",G.full?"A Button - Get in line":G.need&&picker()&&mine(picker())?"A Button - Stand By":null]}[s]));
 if(G.box){if(G.box.kind==="ask")window2(G.box.sel);else blue(G.box.lines)}
 if(G.note&&s!=="lobby"&&s!=="main")TC(G.note.s,0,408,.5,.52,{bw:640,al:1,col:RGB.gold,z:.3})}
function titleRect(){const u=Math.min(1,G.ttl/51),x=320+(-25.2*(1-u))/PX,w=128.7,h=5.1;const off=1-u;return[[x-w,wY(20)-h,x+w,wY(20)+h,off,0,1,1]].map(r=>{r[0]=x-w+2*w*off;return r})}
// ---------------------------------------------------------------- crown, group, music, profiles, new room
const SONGS=["The game's music","Menu 1","Menu 2","Menu 3","Battlefield","Final Destination","Princess Peach's Castle","Rainbow Cruise","Kongo Jungle","Jungle Japes","Great Bay","Saria's Theme","Temple","Brinstar","Brinstar Depths","Yoshi's Story","Yoshi's Island","Fountain of Dreams","Green Greens","Corneria","Venom","Pokemon Stadium","Poke Floats","Mute City","Big Blue","Onett","Mother 2","Fourside","Icicle Mountain","Mushroom Kingdom","Mushroom Kingdom II","Super Mario Bros. 3","Dr. Mario","Fire Emblem","Mach Rider","Balloon Fight","Flat Zone","Dream Land (N64)","Yoshi's Island (N64)","Kongo Jungle (N64)","Multi-Man Melee 1","Multi-Man Melee 2","Targets","How to Play","Opening"];
const CN=["Captain Falcon","Donkey Kong","Fox","Mr. Game & Watch","Kirby","Bowser","Link","Luigi","Mario","Marth","Mewtwo","Ness","Peach","Pikachu","Ice Climbers","Jigglypuff","Samus","Yoshi","Zelda","Falco","Young Link","Dr. Mario","Roy","Pichu","Ganondorf"];
const CK=[6,5,4,4,6,4,5,4,5,5,4,4,5,4,4,5,5,6,5,4,5,5,5,4,5];
const GRID=[21,8,7,5,12,17,1,0,24,19,2,11,14,4,16,18,6,20,-1,23,13,15,10,3,9,22];
const PAL=[["Red",230,56,58],["Blue",47,111,255],["Yellow",232,184,32],["Green",47,176,80],["Teal",35,196,181],["Purple",154,92,255],["Orange",255,138,42],["Pink",255,95,168],["White",240,240,245],["Grey",120,120,140]];
const f3=c=>c?[c[0]/255,c[1]/255,c[2]/255]:[.42,.42,.48];
const P0=()=>[{n:"You",c:0,k:0,col:PAL[0].slice(1)},{n:"Max",tag:"KIM",c:4,k:2,col:PAL[4].slice(1)},{n:"Bracket",tag:"ANN",c:2,k:1,col:PAL[1].slice(1)},{n:"Secondary",c:16,k:3,col:null}];
let PR=P0();
G.ms=[];G.group=[];G.gc=0;G.pend=null;G.inv=0;
const top_=()=>G.ms[G.ms.length-1],leader=()=>G.group.find(m=>m.lead)||{},owner=()=>G.host?ME:"Ann",gm=n=>G.group.find(m=>m.n===n);
const prof=m=>m.pr>=0?PR[m.pr]:null;
// a member as a drawable player: this PC's take their profile's fighter and colour
const seen=m=>{const p=prof(m),q=pl(m.n)||{};return{n:m.n,c:p?p.c:q.c===undefined?-1:q.c,k:p?p.k:q.k||0,col:p?p.col:m.col}};
const L0=JSON.stringify([L.players,L.rooms]);
// a player's name as shown: this PC's players go by their profile's
const nm=n=>{const m=gm(n),p=m&&m.local&&prof(m);return p?p.n:n};
const homeGroup=()=>{G.group=G.group.filter(m=>m.local);if(!G.group.length)G.group=[{n:ME,local:1,pr:0,ctl:1}];G.group.forEach(m=>m.lead=m.n===ME?1:0);G.inv=0;G.gc=Math.min(G.gc,cells()-1)};
// into a lobby. full: the sample group (Max, Kim) and first profiles; else the group as it was made on the first page
function crew(full){[L.players,L.rooms]=JSON.parse(L0);G.set.p=16;pl("Lu").st="Away";pl("Jo").st="";G.pend=null;
 if(full){PR=P0();G.group=[{n:ME,local:1,pr:0,lead:1,ctl:1},{n:"Max",local:2,pr:1,ctl:2},{n:"Kim",col:pl("Kim").col}];G.inv=0}else{homeGroup();G.inv=G.group.length<4?260:0}
 G.group.forEach(m=>{const p=prof(m);if(m.local===2&&!pl(m.n))L.players.splice(1,0,{n:m.n,c:p&&p.c>=0?p.c:0,k:p?p.k:0,guest:ME});if(m.local)sync(m)})}
// made pictures: Melee has no crown on the disc. Outlined in black as its text is; the gold is the selection's own.
const PIC={};function pic(k,w,h,f){if(PIC[k]!==undefined)return PIC[k];const e=document.createElement("canvas");e.width=w;e.height=h;const x=e.getContext("2d");f(x);return PIC[k]=HSD.addTex(w,h,new Uint8Array(x.getImageData(0,0,w,h).data.buffer))}
const crownTex=()=>pic("crown",64,64,x=>{const p=new Path2D("M10 50 L6 20 L20 32 L32 10 L44 32 L58 20 L54 50 Z"),g=x.createLinearGradient(0,10,0,54);x.lineJoin="round";x.strokeStyle="#000";x.lineWidth=9;x.stroke(p);g.addColorStop(0,"#fff");g.addColorStop(.45,"#f4f4f4");g.addColorStop(1,"#a8a8a8");x.fillStyle=g;x.fill(p);x.fillStyle="#6a6a6a";x.fillRect(11,42,42,3);x.fillStyle="#fff";for(const[a,b]of[[6,20],[32,10],[58,20]]){x.beginPath();x.arc(a,b,4,0,7);x.lineWidth=2.5;x.stroke();x.fill()}});
const discTex=()=>pic("disc",64,64,x=>{const g=x.createRadialGradient(32,32,8,32,32,31);g.addColorStop(0,"rgba(255,255,255,.35)");g.addColorStop(.82,"rgba(255,255,255,.6)");g.addColorStop(.95,"rgba(255,255,255,1)");g.addColorStop(1,"rgba(255,255,255,0)");x.fillStyle=g;x.fillRect(0,0,64,64)});
const sparkTex=()=>pic("spark",64,64,x=>{x.translate(32,32);x.fillStyle="#fff";for(let i=0;i<8;i++){x.rotate(Math.PI/4);const l=i%2?16:31;x.beginPath();x.moveTo(0,-l);x.lineTo(4,-6);x.lineTo(-4,-6);x.fill()}x.beginPath();x.arc(0,0,9,0,7);x.fill()});
function crown(x,yc,s){const u=Math.abs((G.ring%50)-25)/25;rects(crownTex(),[[x,yc-s/2,x+s,yc+s/2]],[1,.72+.12*u,.12+.2*u,1],{rgb:1})}
const mark=(x,yc)=>{rects(-1,[[x,yc-4.6,x+9.4,yc+4.6]],[0,0,0,1]);rects(-1,[[x+.8,yc-3.8,x+8.6,yc+3.8]],[1,.6,.1,1]);TC("G",x-1,yc-.2,.27,.3,{bw:11.4,al:1,col:[.08,.04,0,1]})};
// ---- a window over the page: the page dims, the tray's window opens from its middle
function modal(x0,y0,x1,y1,title,right){const m=top_();const u=Math.min(1,m.t/9),yc=(y0+y1)/2,h=((y1-y0)/2-4)*u;rects(-1,[[x0+4,yc-h,x1-4,yc+h]],[.03,.03,.07,.94]);return win(x0,y0,x1,y1,title,right,m.t)}
function arrows(a,b,yc,on,l,r){for(const[x,d,p]of[[a-3,-1,l],[b+3,1,r]]){const k=p?1.5:0;for(let i=0;i<5;i++)rects(-1,[[x+d*(i+k)-.6,yc-4.6+i,x+d*(i+k)+.6,yc+4.6-i]],p?[1,1,1,1]:on?[1,.8,.3,1]:[.55,.48,.36,1])}}
// Tournament's option rows, small: {n name, v value, ar arrows, h heading, g gold, r right-hand word}
function rows(x0,x1,y0,P,s,it,cur,from,n,vx){const w=x1-x0;let y=y0;for(let i=from;i<it.length&&i<from+n;i++,y+=P){const q=it[i],sel=i===cur;if(q.h){TC(q.h,x0+3,y+2,.3,.34,{col:RGB.grey});rects(-1,[[x0+8+SIS.width(q.h,{sc:[.3,.34]}),y+2,x1-4,y+2.8]],[.45,.45,.5,.7]);continue}
  const a=vx||w*.5,b=w-31*s-(q.ar?9:3);plate(x0,y,w,s,sel,q.v!==undefined?[a,b]:null);TM(q.n,x0+15*s+3,y,s*.56,s*.62,{bw:(q.v!==undefined?a-(q.ar?12:4):w-(q.r?150:50)*s)-15*s-3,fit:1,col:q.g?RGB.gold:q.d?RGB.dim:RGB.w});
  if(q.v!==undefined){TM(q.v,x0+a+3,y,s*.52,s*.58,{bw:b-a-6,al:1,fit:1});if(q.ch!==undefined){chanBar(x0+a+6,x0+b-38,y,9,q.ch,q.cv);TC(q.cv<0?"-":String(q.cv),x0+b-36,y+.4,s*.5,s*.56,{bw:34,al:1})}if(q.sw!==undefined){const c=q.sw?f3(q.sw):[.1,.1,.12];rects(-1,[[x0+a+5,y-7,x0+a+21,y+7]],[0,0,0,1]);rects(-1,[[x0+a+6,y-6,x0+a+20,y+6]],[c[0],c[1],c[2],1])}if(q.ar)arrows(x0+a,x0+b,y,sel,sel&&G.al>0,sel&&G.ar>0)}if(q.r)TM(q.r,x1-44*s-(q.rw||70),y,s*.5,s*.56,{bw:q.rw||70,al:2,fit:1,col:q.rc||RGB.grey})}}
const more=(x,y,a,b)=>{if(a>0)TC(a+" more above",x,y,.32,.36,{col:RGB.gold});if(b>0)TC(b+" more below",x+(a>0?92:0),y,.32,.36,{col:RGB.gold})};
const keep=(m,n,N)=>{m.top=Math.max(0,Math.min(m.top||0,N-n));if(m.cur<m.top)m.top=m.cur;if(m.cur>=m.top+n)m.top=m.cur-n+1};
const open=(k,o)=>{G.ms.push(Object.assign({k,t:0,cur:0,top:0},o));G.pul=10},close=()=>G.ms.pop();
// ---- the group window
function member(m,x0,y0,x1,y1,sel){const q=seen(m),c=f3(q.col),t=S4.models[12][15].d[0].tex[0].im;rects(-1,[[x0+2,y0+2,x1-2,y1-2]],[c[0]*.5,c[1]*.5,c[2]*.5,.42]);
 if(q.c>=0)emblem(q.c,(x0+x1)/2+12,(y0+y1)/2+2,.62,[c[0],c[1],c[2],.4]);nineT(t,x0,y0,x1,y1,4.9,.6,[Math.min(1,c[0]*1.1+.08),Math.min(1,c[1]*1.1+.08),Math.min(1,c[2]*1.1+.08),1]);
 TC(m.local===1?"THIS PC":m.local?"GUEST":"ONLINE",x0+5,y0+9,.27,.31,{col:m.local?RGB.green:PORT[1]});if(m.lead)crown(x1-17,y0+9.5,13);
 if(PB)stock(q.c,q.k,x0+9,y0+32,q.c<0?20:24);else if(q.c>=0)face(q,x0+21,y0+32,.42,false);else{TC("?",x0+6,y0+32,.6,.7,{bw:30,al:1,col:RGB.grey})}
 TC(nm(m.n),x0+39,y0+32,.38,.44,{bw:x1-x0-43,fit:1,col:m.n===ME?RGB.gold:RGB.w});
 const r=G.scr==="lobby"&&inRoom(m.n);TC(r?r.n:m.local===1?"This PC":m.local?"Controller "+m.ctl:"In the lobby",x0+5,y1-8,.29,.33,{bw:x1-x0-10,fit:1,col:[.8,.8,.86,1]});if(sel)cursor(wx((x0+x1)/2),wy((y0+y1)/2),(x1-x0)*PX,(y1-y0)*PX)}
const EC=[0,[-3.6,.4],[-3.7,.5],[-3.7,.55],[-4.3,.7],[-3,1],[-2.6,.7],[-2.9,.4],[-4,.35],[-2.8,.5],[-3,.8],[-3.2,.7],[-3,.6],[-3.1,1.1]];
function emblem(c,x,yc,s,tint){const e=EC[EMB[c]+1];HSD.draw(S4.models[10],{f:0,t:[wx(x)-e[0]*s,wy(yc)-e[1]*s,0],s:[s,s,1],tint,hide:new Set([...Array(13).keys()].map(k=>k+1).filter(k=>k!==EMB[c]+1))})}
const cells=()=>G.group.length+(G.group.length<4?1:0);
function groupWin(X0,X1,Y0){X0=X0||LX0;X1=X1||LX1;Y0=Y0||315;const g=G.group,ld=leader();if(!win(X0,Y0,X1,Y0+94,"GROUP  "+g.length+" / 4",""))return;TC(g.length<2?"Just you":"Leader: "+(ld.n===ME?"you":ld.n),X1-130,Y0+12,.34,.38,{bw:118,al:2,col:RGB.grey});
 const w=(X1-X0-20-15)/4;for(let i=0;i<cells();i++){if(G.win<10+i*3)break;const x0=X0+10+i*(w+5),x1=x0+w,y0=Y0+26,y1=Y0+87,sel=G.focus==="group"&&G.gc===i;
  if(i<g.length){member(g[i],x0,y0,x1,y1,sel);continue}
  nineT(S4.models[12][15].d[0].tex[0].im,x0,y0,x1,y1,4.9,.6,[.5,.5,.55,1]);TC(G.scr==="main"?"+ Add player":"+ Invite",x0+6,y0+20,.42,.48,{bw:w-12,al:1,fit:1,col:sel?RGB.gold:RGB.w});TC(G.scr==="main"?"START on":"or START on",x0,y0+38,.28,.32,{bw:w,al:1,col:RGB.grey});TC("another controller",x0+3,y0+49,.28,.32,{bw:w-6,al:1,fit:1,col:RGB.grey});if(sel)cursor(wx((x0+x1)/2),wy((y0+y1)/2),w*PX,(y1-y0)*PX)}}
// ---- the players window: the owner with the crown first, then everyone else
const others=()=>L.players.filter(p=>p.n!==owner()),whoAt=i=>i<0?pl(owner()):others()[i],vp=()=>G.set.chat===1?20:7;
function where(q){if(q.st)return q.st;const r=inRoom(q.n);if(r)return r.n+(r.p.includes(q.n)?r.res&&r.res.t>24&&r.res.t<206?(r.p.indexOf(q.n)<r.size/2?0:1)===r.res.w?", won":", out":r.play?", playing":", select":", waiting");return q.guest?(q.guest===ME?"Your":q.guest+"'s")+" guest":"In the lobby"}
function playersWin(){const O=others(),VP=vp(),yb=G.set.chat===1?409:247;if(!win(RX0,86,RX1,yb,"PLAYERS",L.players.length+" / "+(G.host&&G.set.p>=L.players.length?G.set.p:16)))return;const on=G.focus==="players",X0=RX0+9,X1=RX1-9;
 const row=(q,y,i,cr)=>{const r=inRoom(q.n),W=where(q),pw=r&&r.play&&r.p.includes(q.n);rects(-1,[[X0,y-5.7,X1,y+5.7]],[0,0,0,.72]);let x=X0+4;if(cr){crown(x-1,y-.6,13);x+=15}if(q.n!==ME&&gm(q.n)){mark(x,y);x+=13}
  TC(nm(q.n),x,y-.4,.38,.42,{bw:X0+72-x,fit:1,col:q.n===ME?RGB.gold:q.st==="Away"?RGB.dim:RGB.w});TC(W,X0+74,y-.4,.33,.38,{bw:X1-X0-78,al:2,fit:1,col:r&&r.res&&W.endsWith("won")?RGB.gold:pw&&!W.endsWith("out")?RGB.green:q.st==="Invited"?RGB.gold:RGB.grey});if(on&&G.pl===i)cursor((wx(X0)+wx(X1))/2,wy(y),(X1-X0)*PX,11.8*PX)};
 TC("OWNER",X0+2,115,.28,.32,{col:RGB.grey});row(pl(owner()),126.5,-1,1);TC("PLAYERS",X0+2,139,.28,.32,{col:RGB.grey});for(let i=0;i<VP&&i+G.ptop<O.length;i++)row(O[i+G.ptop],150.5+i*12.4,i+G.ptop);const m=O.length-G.ptop-VP;more(X0+3,yb-8,m>0?0:G.ptop,m)}
// ---- the windows over the page
const NR=[["h","RULES"],["name","Room name"],["gm","Game mode",["Off","Camera Mode","Stamina Mode","Super Sudden Death","Giant Melee","Tiny Melee","Invisible Melee","Fixed-Camera Mode","Single-Button Mode","Lightning Melee","Slo-Mo Melee"].map((s,i)=>i?s:"Melee")],["mode","Rules",["Time","Stock","Coin","Bonus"]],["st","Stocks",[1,99]],["tm","Time limit",[0,99]],["hc","Handicap",["Off","Auto","On"]],["dr","Damage ratio",[5,20]],["ss","Stage selection",["On","Random","Ordered","Turns","Loser","Strike"]],["rs","Random stages"],["tb","Team Battle",["Off","On"]],
 ["h","ADDITIONAL RULES"],["sk","Skip results",["Off","On"]],["h","SETS"],["set","Set",["Off","Best of 3","Best of 5","First to 5","First to 10","Best of 7"]],["sg","Set stages",["FD starter","Stadium starter"]],["rb","Salty runback",["Off in sets","On","Off"]],
 ["h","ROOM RULES"],["pt","Ports",[2,4]],["pb","Close ports by",["Owner","Anyone"]],["wn","Who plays next",["Winner stays","Winner leaves","Leaves after 2 wins","Leaves after 3 wins","Leaves after 4 wins","Leaves after 5 wins","Owner stays"]],["sc","Stage choice",["Pick","Strike"]],["fs","First strike",["Random","Loser","Winner"]],["sp","Spectators",["Off","On"]],["jn","Joining",["Closed","Open"]],["next","Next: choose your port"]];
const STG=["Peach's Castle","Rainbow Cruise","Great Bay","Kongo Jungle","Yoshi's Story","Fountain of Dreams","Brinstar","Pokemon Stadium","Mute City","Corneria","Icicle Mountain","Fourside","Jungle Japes","Temple","Yoshi's Island","Brinstar Depths","Green Greens","Onett","Big Blue","Poke Floats","Mushroom Kingdom II","Venom","Mushroom Kingdom","Flat Zone","Battlefield","Final Destination","Dream Land","Yoshi's Island (N64)","Kongo Jungle (N64)"];
const newDraft=()=>({name:"Room "+(L.rooms.length+1),gm:0,mode:1,st:4,tm:8,hc:0,dr:10,ss:0,rs:STG.map(()=>1),tb:0,sk:0,set:0,sg:0,rb:0,pt:4,pb:0,wn:0,sc:0,fs:0,sp:1,jn:1});
function nrVal(d,[k,,o]){if(k==="name")return d.name;if(k==="rs"){const n=d.rs.filter(x=>x).length;return n===29?"Every stage":n+" stages"}if(k==="next")return;if(k==="tm")return d.tm?d.tm+":00":"None";if(k==="dr")return(d.dr/10).toFixed(1);return typeof o[0]==="number"?String(d[k]):o[d[k]]}
const invitees=()=>L.players.filter(p=>p.n!==ME&&!p.guest&&!gm(p.n));
const desc=p=>(p.c<0?"No default character":CN[p.c]+", costume "+(p.k+1))+(p.tag?", tag "+p.tag:"");
const colName=p=>{if(!p.col)return"None";const q=PAL.find(x=>x[1]===p.col[0]&&x[2]===p.col[1]&&x[3]===p.col[2]);return q?q[0]:"Custom"};
const who=m=>m.g.local===1?"YOU":"CONTROLLER "+m.g.ctl;
const edRows=d=>[{n:"Name",v:d.n},{n:"Tag",v:d.tag||"No tag",ar:1},{n:"Character",v:d.c<0?"No default":CN[d.c]},{n:"Costume",v:d.c<0?"-":"Costume "+(d.k+1),ar:1},{n:"Colour",v:colName(d),ar:1,sw:d.col},...["Red","Green","Blue"].map((n,i)=>({n,v:"",ar:1,ch:i,cv:d.col?d.col[i]:-1})),{n:"Rumble",v:buzzes(d)?"On":"Off",ar:1},{n:"Done",g:1}];
const MW={
music(m){const ok=modal(150,86,490,409,"LOBBY MUSIC",(m.cur+1)+" / "+SONGS.length);if(ok){keep(m,12,SONGS.length);rows(168,472,125,21.6,.64,SONGS.map((n,i)=>({n,r:m.play===i?"Playing":G.set.mu===i?"Chosen":"",rc:m.play===i?RGB.green:RGB.gold})),m.cur,m.top,12);more(172,392,m.top,SONGS.length-m.top-12)}
 return["Choose the lobby's music.",[["A","Choose"],["Y",m.play===m.cur?"Stop":"Listen"],["B","Back"]]]},
room(m){const it=NR.map(r=>r[0]==="h"?{h:r[1]}:{n:r[1],v:nrVal(m.d,r),ar:!!r[2],g:r[0]==="next"});if(modal(112,86,528,409,"NEW ROOM")){keep(m,12,it.length);if(m.cur===1)m.top=0;rows(130,510,125,21.6,.64,it,m.cur,m.top,12,170);more(134,392,m.top,it.length-m.top-12)}
 return["Set the room's rules.",[["A",m.cur===1?"Type":NR[m.cur][0]==="rs"?"Choose":"Next"],["START","Port"],["B","Back"]]]},
stages(m){if(modal(70,86,570,409,"RANDOM STAGES",m.d.rs.filter(x=>x).length+" / 29"))for(let i=0;i<29;i++){const x=84+(i%2)*238,y=122+(i>>1)*18.7;rows(x,x+232,y,20,.56,[{n:STG[i],v:m.d.rs[i]?"On":"Off"}],i===m.cur?0:-1,0,1,172)}
 return["Choose the random stages.",[["A","On / Off"],["B","Done"]]]},
invite(m){if(G.scr==="main"){if(modal(150,120,490,340,"ADD A PLAYER",G.group.length+" / 4")){m4(8,{f:G.spin,t:[wx(320),wy(196)+11,.1],hide:new Set([1])});TC("Press any button",170,258,.56,.62,{bw:300,al:1});TC("on another controller",170,280,.56,.62,{bw:300,al:1,fit:1});TC("They join as your guest and go into the lobby with you.",166,306,.34,.39,{bw:308,al:1,fit:1,col:RGB.grey});TC("Players online: invite them in the lobby.",166,322,.34,.39,{bw:308,al:1,fit:1,col:RGB.grey})}return["Add a player.",[["START","Add guest"],["B","Back"]]]}
 const it=invitees();if(modal(92,120,548,372,"INVITE TO YOUR GROUP",G.group.length+" / 4")){TC("ON THIS PC",108,156,.3,.34,{col:RGB.grey});m4(8,{f:G.spin,t:[wx(196),wy(228)+11,.1],hide:new Set([1])});TC("Press any button",108,300,.44,.5,{bw:176,al:1});TC("on another controller",108,317,.44,.5,{bw:176,al:1,fit:1});TC("They play as a guest of this PC.",108,337,.31,.36,{bw:176,al:1,fit:1,col:RGB.grey});
  rects(-1,[[294,152,295,356]],[.6,.6,.64,.6]);TC("IN THE LOBBY",306,156,.3,.34,{col:RGB.grey});keep(m,8,it.length);rows(304,534,175,21.6,.64,it.map(p=>({n:p.n,r:p.st==="Invited"?"Invited":"",rc:RGB.gold})),m.cur,m.top,8);more(308,348,m.top,it.length-m.top-8)}
 return["Invite to your group.",[["A","Invite"],["START","Add guest"],["B","Back"]]]},
player(m){const h=40+m.o.length*24,y=Math.min(300,Math.max(130,m.y));if(modal(388,y-20,584,y-20+h+8,m.n))rows(400,572,y+17,24,.66,m.o.map(n=>({n})),m.cur,0,3);return[null,[["A","Choose"],["B","Back"]]]},
invited(m){if(modal(140,160,500,326,"GROUP INVITE")){const q=pl(m.n);face(q,184,226,.72,false);TC(m.n+" invites you",226,212,.56,.62,{bw:250,fit:1});TC("to their group.",226,234,.56,.62,{bw:250,fit:1});TC("A group joins rooms and picks its ports together.",156,268,.33,.38,{bw:328,al:1,fit:1,col:RGB.grey});["Join","Decline"].forEach((n,i)=>rows(160+i*164,316+i*164,297,24,.72,[{n}],m.cur===i?0:-1,0,1))}
 return["Join "+m.n+"'s group?",[["A","Choose"],["B","Decline"]]]},
profile(m){const cur=prof(m.g),O=PR.map((p,i)=>i).filter(i=>i!==m.g.pr);if(modal(LX0,86,RX1,438,"PROFILE - "+who(m))){
  const x0=66,y0=116,x1=246,y1=398,c=f3(cur&&cur.col);rects(-1,[[x0+2,y0+2,x1-2,y1-2]],[c[0]*.4,c[1]*.4,c[2]*.4,.45]);nineT(S4.models[12][15].d[0].tex[0].im,x0,y0,x1,y1,7,.6,[Math.min(1,c[0]+.1),Math.min(1,c[1]+.1),Math.min(1,c[2]+.1),1]);TC("PLAYING AS",x0+10,y0+13,.31,.35,{col:RGB.grey});
  if(cur){if(cur.c>=0){portrait(cur.c,cur.k,x0+31,164,128,c)}else logo(156,236,104);TC(cur.n,x0+8,y0+34,.72,.8,{bw:x1-x0-16,al:1,fit:1,col:RGB.gold});TC(desc(cur),x0+8,316,.4,.45,{bw:x1-x0-16,al:1,fit:1});rects(-1,[[x0+30,331,x1-30,336]],[c[0],c[1],c[2],1]);TC(cur.col?"Player colour: "+colName(cur):"The port's colours",x0+8,347,.34,.39,{bw:x1-x0-16,al:1,col:RGB.grey})}else TC("No profile yet",x0+8,y0+120,.5,.56,{bw:x1-x0-16,al:1,col:RGB.grey});
  rows(x0+10,x1-10,378,24,.7,[{n:cur?"Edit profile":"New profile"}],m.cur===0?0:-1,0,1);
  TC("OTHER PROFILES ON THIS PC",260,122,.31,.35,{col:RGB.grey});const N=O.length+1;m.top2=Math.max(0,Math.min(m.top2||0,N-6));const r=m.cur-1;if(r>=0){if(r<m.top2)m.top2=r;if(r>m.top2+5)m.top2=r-5}
  for(let i=m.top2;i<N&&i<m.top2+6;i++){const y=149+(i-m.top2)*43,sel=r===i;if(i===O.length){rows(258,572,y,24,.8,[{n:"+ New profile",r:"name, tag, colour...",rw:120}],sel?0:-1,0,1);continue}const p=PR[O[i]],d=f3(p.col),t=S4.models[12][15].d[0].tex[0].im;rects(-1,[[260,y-17,570,y+17]],[.05,.05,.08,.9]);rects(-1,[[261,y-16,266,y+16]],[d[0],d[1],d[2],1]);nineT(t,258,y-19,572,y+19,4.9,.6,[.55,.55,.6,1]);if(p.c>=0)face(p,290,y,.5,false);else logo(290,y,34);stock(p.c,p.k,316,y,18);TC(p.n,340,y-7,.48,.54,{bw:126,fit:1});TC(desc(p),340,y+9,.33,.38,{bw:180,fit:1,col:RGB.grey});const u=G.group.find(g=>g!==m.g&&g.local&&PR[g.pr]===p);if(u)TC("On controller "+u.ctl,470,y,.33,.38,{bw:92,al:2,fit:1,col:RGB.gold});if(sel)cursor((wx(258)+wx(572))/2,wy(y),314*PX,38*PX)}}
 return[m.fresh&&m.g.pr<0?"Pick a profile to play as a guest.":"Choose a profile.",[["A",m.cur===0?cur?"Edit":"New":m.cur>O.length?"New":"Play as it"],["Y","Delete"],["B",m.fresh&&m.g.pr<0?"Cancel":"Done"]]]},
edit(m){const d=m.d,c=d.col?f3(d.col):PORT[0];if(modal(LX0,86,RX1,438,m.walk?"NEW PROFILE":"PROFILE - "+who(m))){rows(68,378,122,29,.8,edRows(d),m.cur,0,10,118);preview(d,486,122)}
 return[["Name the profile.","Choose a name tag.","Choose a character.","Choose a costume.","Choose a colour.","Mix the colour.","Mix the colour.","Mix the colour.","Turn the Rumble feature on or off.","Save the profile."][m.cur],[["A",m.cur===1?"Tags":m.cur===4?"Colours":m.cur===8?"Rumble":m.cur===9?"Done":"Choose"],["START","Done"],["B","Done"]]]}};
// ---------------------------------------------------------------- the select's costume portraits and the stock icons (from the disc)
let PB=null,PI={};async function loadPics(){const z=Uint8Array.from(atob(PICS),c=>c.charCodeAt(0)),b=new Uint8Array(await new Response(new Blob([z]).stream().pipeThrough(new DecompressionStream("deflate"))).arrayBuffer()),n=new DataView(b.buffer).getUint32(0,true);for(const q of JSON.parse(new TextDecoder().decode(b.subarray(4,4+n))))PI[q[0]+q[1]+"_"+q[2]]=q;PB=b.subarray(4+n)}
const pict=(kind,c,k)=>KIT.character(kind,c,k);
// nobody chosen: the Smash logo, the HUD's own, in w x .8 w
function logo(x,y,w,col){const t=pict("m",0,0);if(t>=0)rects(t,[[x-w/2,y-w*.4,x+w/2,y+w*.4]],col||[1,1,1,1],{rgb:1})}
const sk=(c,k)=>c<0?pict("s",-1,0):pict("s",c,k);
function stock(c,k,x,yc,s,a){const t=sk(c,k);if(t>=0)rects(t,[[x,yc-s/2,x+s,yc+s/2]],[1,1,1,a||1],{rgb:1});else TC("?",x-2,yc,.4,.46,{bw:s+4,al:1,col:RGB.grey})}
// a costume's portrait on its door: the player's colour, the series emblem behind, the door's window line
function stockTurn(c,k,x,y,s,a,ang){const t=sk(c,k);if(t<0)return;const C=Math.cos(ang)*s/2,S=Math.sin(ang)*s/2,q=(u,v)=>[wx(x+u*C-v*S),wy(y+u*S+v*C),0,(u+1)/2,(v+1)/2],A=q(-1,-1),B=q(1,-1),E=q(1,1),F=q(-1,1);HSD.quads(t,[...A,...B,...E,...A,...E,...F],[1,1,1,a],{rgb:1})}
function portrait(c,k,x0,y0,h,col){const w=h*136/188,q=[col[0],col[1],col[2]],x1=x0+w+8,y1=y0+h+8;rects(-1,[[x0+1,y0+1,x1-1,y1-1]],[q[0]*.42,q[1]*.42,q[2]*.42,.92]);const t=c<0?-1:pict("p",c,k);if(c>=0)emblem(c,(x0+x1)/2,(y0+y1)/2,h/105,[0,0,0,.4]);
 if(t>=0)rects(t,[[x0+4,y0+4,x1-4,y1-4]],[1,1,1,1],{rgb:1});else if(c>=0)face({c,k},(x0+x1)/2,(y0+y1)/2,h/90,false);nineT(S4.models[12][15].d[0].tex[0].im,x0,y0,x1,y1,5,.6,[Math.min(1,q[0]+.12),Math.min(1,q[1]+.12),Math.min(1,q[2]+.12),1]);return x1}
// ---- lines and round pictures the connecting window needs
const lineTex=()=>pic("line",4,32,x=>{const g=x.createLinearGradient(0,0,0,32);g.addColorStop(0,"rgba(255,255,255,0)");g.addColorStop(.22,"rgba(255,255,255,1)");g.addColorStop(.78,"rgba(255,255,255,1)");g.addColorStop(1,"rgba(255,255,255,0)");x.fillStyle=g;x.fillRect(0,0,4,32)});
const glowTex=()=>pic("glow",64,64,x=>{const g=x.createRadialGradient(32,32,0,32,32,32);g.addColorStop(0,"#fff");g.addColorStop(.3,"rgba(255,255,255,.55)");g.addColorStop(1,"rgba(255,255,255,0)");x.fillStyle=g;x.fillRect(0,0,64,64)});
const ringTex=()=>pic("ring",128,128,x=>{x.strokeStyle="#fff";x.lineWidth=5;x.beginPath();x.arc(64,64,58,0,7);x.stroke()});
const blob=(t,x,y,r,col,add)=>rects(t,[[x-r,y-r,x+r,y+r]],col,{rgb:1,add});
// a mitred ribbon along points, from t0 to t1 of its length
function ribbon(P,w,col,t0,t1,add,tex){t0=t0||0;t1=t1===undefined?1:t1;const L=[0];for(let i=1;i<P.length;i++)L.push(L[i-1]+Math.hypot(P[i][0]-P[i-1][0],P[i][1]-P[i-1][1]));const N=L[P.length-1],a=Math.max(0,t0)*N,b=Math.min(1,t1)*N;if(b<=a)return;const at=d=>{let i=1;while(i<P.length-1&&L[i]<d)i++;const k=(d-L[i-1])/(L[i]-L[i-1]);return[P[i-1][0]+(P[i][0]-P[i-1][0])*k,P[i-1][1]+(P[i][1]-P[i-1][1])*k]};
 const Q=[at(a)];for(let i=1;i<P.length-1;i++)if(L[i]>a+.01&&L[i]<b-.01)Q.push(P[i]);Q.push(at(b));const n=Q.map((q,i)=>{const d=(u,v)=>{const x=v[0]-u[0],y=v[1]-u[1],l=Math.hypot(x,y)||1;return[-y/l,x/l]};const A=i?d(Q[i-1],q):d(q,Q[1]),B=i<Q.length-1?d(q,Q[i+1]):A;let x=A[0]+B[0],y=A[1]+B[1];const l=Math.hypot(x,y)||1;x/=l;y/=l;const m=Math.min(2,1/Math.max(.3,x*A[0]+y*A[1]));return[x*m*w/2,y*m*w/2]}),V=[];
 for(let i=0;i<Q.length-1;i++){const c=(j,s)=>[wx(Q[j][0]+s*n[j][0]),wy(Q[j][1]+s*n[j][1]),0,tex===undefined?.5:j/(Q.length-1),s>0?1:0];const A=c(i,-1),B=c(i,1),C=c(i+1,1),E=c(i+1,-1);V.push(...A,...B,...C,...A,...C,...E)}HSD.quads(tex===undefined?lineTex():tex,V,col,{rgb:1,add})}
const along=(P,t)=>{let N=0;const L=P.slice(1).map((p,i)=>{const l=Math.hypot(p[0]-P[i][0],p[1]-P[i][1]);N+=l;return l});let d=t*N;for(let i=0;i<L.length;i++){if(d<=L[i])return[P[i][0]+(P[i+1][0]-P[i][0])*d/L[i],P[i][1]+(P[i+1][1]-P[i][1])*d/L[i]];d-=L[i]}return P[P.length-1]};
// ---- the electric line: drawn once as whole pictures (edge and track, core, glow), so its corners and its glow are one
// piece; how much of it is lit is a smooth amount along x (the path never turns back)
const LW=640,LH=300,LK=2;function lineSet(Z,x0,yc){const path=x=>{x.setTransform(LK,0,0,LK,-x0*LK,LH/2-yc*LK);x.lineJoin="round";x.lineCap="round";x.beginPath();Z.forEach(p=>x.lineTo(p[0],p[1]))},st=(x,w,c)=>{x.lineWidth=w;x.strokeStyle=c;x.stroke()};
 return{x0,y0:yc-LH/2/LK,track:pic("ltrack",LW,LH,x=>{path(x);st(x,11,"#000");st(x,7.5,"#0c1f52");st(x,5,"#17347e");x.translate(0,-1);st(x,1.4,"#2f57b8")}),
  glow:pic("lglow",LW,LH,x=>{path(x);for(let i=0;i<22;i++)st(x,46*Math.pow(1-i/22,1.35)+3,"rgba(255,255,255,"+(.012+.05*Math.pow(i/22,2)).toFixed(4)+")")}),
  core:pic("lcore",LW,LH,x=>{path(x);st(x,7,"rgba(255,255,255,.35)");st(x,5.4,"rgba(255,255,255,.8)");st(x,4,"#fff")}),
  hot:pic("lhot",LW,LH,x=>{path(x);st(x,3,"rgba(255,255,255,.45)");st(x,1.7,"#fff")})}}
function strip(L,t,col,f,add){const W=LW/LK,H=LH/LK,D=2.5;let a=null,s=0;const put=(u0,u1,v)=>{if(v>.004&&u1>u0)rects(t,[[L.x0+u0,L.y0,L.x0+u1,L.y0+H,u0/W,0,u1/W,1]],[col[0],col[1],col[2],(col[3]===undefined?1:col[3])*v],{rgb:1,add})};
 for(let u=0;u<W;u+=D){const v=Math.round(Math.max(0,Math.min(1,f(L.x0+u+D/2)))*60)/60;if(v!==a){if(a!==null)put(s,u,a);a=v;s=u}}put(s,W,a)}
const smooth=(a,b,x)=>{const u=Math.max(0,Math.min(1,(x-a)/(b-a)));return u*u*(3-2*u)};
// a small discharge with tapering ends
const arcTex=()=>pic("arc",64,32,x=>{const d=x.createImageData(64,32);for(let j=0;j<32;j++)for(let i=0;i<64;i++){const v=Math.abs(j-15.5)/16,u=Math.min(1,Math.min(i,63-i)/16),k=(j*64+i)*4;d.data[k]=d.data[k+1]=d.data[k+2]=255;d.data[k+3]=255*u*Math.min(1,Math.exp(-v*v*7)*.5+Math.exp(-v*v*60))}x.putImageData(d,0,0)});
function arc(x,y,ang,len,seed,a){const P=[];for(let i=0;i<=5;i++){const n=i&&i<5?Math.sin(seed*12.9898+i*78.233)*43758.5453:0,j=(n-Math.floor(n)-.5)*len*.42*(n?1:0);P.push([x+Math.cos(ang)*len*i/5-Math.sin(ang)*j,y+Math.sin(ang)*len*i/5+Math.cos(ang)*j])}ribbon(P,8,[.72,.88,1,a],0,1,1,arcTex())}
// ---- the globe: a ball in the scene's own lights, played by the models' player; the tiles over it are the sphere's
const LAND=[[-168,66,-150,71,-128,70,-110,73,-94,72,-82,73,-78,62,-64,60,-56,52,-66,45,-75,38,-81,31,-81,25,-85,30,-97,27,-97,21,-88,21,-83,9,-92,14,-105,20,-114,31,-124,40,-125,49,-135,58,-152,59,-166,60],[-80,9,-62,10,-50,0,-35,-6,-39,-18,-48,-27,-57,-38,-66,-46,-70,-54,-75,-48,-71,-30,-71,-18,-81,-5],[-52,60,-42,60,-22,70,-20,80,-40,83,-62,80,-54,70],[-17,15,-16,24,-9,32,10,37,20,32,33,31,43,12,51,12,40,-4,40,-16,32,-28,19,-35,12,-18,9,2,-8,5],[-9,37,-9,43,-1,44,0,49,8,54,8,58,20,55,30,60,22,60,17,57,11,58,6,62,20,70,40,67,60,69,75,72,100,77,130,72,160,70,179,67,163,60,158,52,142,58,135,45,128,38,122,38,121,30,109,20,107,10,100,8,98,16,91,22,80,8,72,20,60,25,51,25,58,20,45,13,35,28,36,36,27,37,24,40,14,45,18,40,12,42,5,43,0,39],[114,-22,122,-18,130,-12,137,-12,140,-17,143,-11,153,-26,147,-38,138,-34,130,-32,116,-34],[130,32,136,35,141,38,141,43,145,43,141,35],[-5,50,0,51,1,53,-3,58,-6,57],[95,5,104,-5,115,-8,108,-6,100,1],[109,1,117,6,117,-3,111,-3],[132,-1,146,-6,150,-10,140,-8],[44,-16,50,-16,47,-25,44,-24],[168,-46,175,-41,178,-38,174,-36,172,-42]];
const earthTex=()=>pic("earth",512,256,x=>{const g=x.createLinearGradient(0,0,0,256);g.addColorStop(0,"#9fd0ff");g.addColorStop(.12,"#3c78e0");g.addColorStop(.5,"#1c4fd0");g.addColorStop(.88,"#3c78e0");g.addColorStop(1,"#c8e6ff");x.fillStyle=g;x.fillRect(0,0,512,256);const X=a=>(a+180)*512/360,Y=a=>(90-a)*256/180;
 x.strokeStyle="rgba(190,220,255,.4)";x.lineWidth=1.2;for(let i=0;i<=24;i++){x.beginPath();x.moveTo(i*512/24,0);x.lineTo(i*512/24,256);x.stroke()}for(let i=1;i<12;i++){x.beginPath();x.moveTo(0,i*256/12);x.lineTo(512,i*256/12);x.stroke()}
 x.lineJoin="round";for(const p of LAND){x.beginPath();for(let i=0;i<p.length;i+=2)x.lineTo(X(p[i]),Y(p[i+1]));x.closePath();x.strokeStyle="#0a2468";x.lineWidth=5;x.stroke();const h=x.createLinearGradient(0,40,0,220);h.addColorStop(0,"#eef8ff");h.addColorStop(1,"#8fc0ff");x.fillStyle=h;x.fill();x.strokeStyle="#fff";x.lineWidth=1;x.stroke()}x.fillStyle="#eef8ff";x.fillRect(0,244,512,12)});
let BALL=null;function globe(x,y,r,turn,dim,tiles){if(!BALL){const pos=[],uv0=[],tri=[],A=40,B=20;for(let j=0;j<=B;j++)for(let i=0;i<=A;i++){const u=i/A,v=j/B,a=u*2*Math.PI,b=v*Math.PI;pos.push(Math.sin(b)*Math.sin(a),Math.cos(b),Math.sin(b)*Math.cos(a));uv0.push(u,v)}for(let j=0;j<B;j++)for(let i=0;i<A;i++){const p=j*(A+1)+i;tri.push(p,p+A+1,p+1,p+1,p+A+1,p+A+2)}
  const D=(im,rs,rt,cop,rm)=>({rm,amb:[90,100,130],dif:[255,255,255],al:1,tex:[{im,bl:1,rot:[0,0,0],scl:[1,1,1],tra:[0,0,0],ws:1,wt:1,rs,rt,fl:(cop<<16)|(3<<20)}],mesh:[{fl:0x4000,tri,pos,nrm:pos,uv0}]}),J=(p,d)=>({p,fl:0,r:[0,0,0],s:[1,1,1],t:[0,0,0],d});
  const tile=S1.models[5].flatMap(j=>j.d).find(d=>d.tex.length).tex[0].im;const T=D(tile,1,1,4,1),tp=[],tu=[],tt=[],bands=[[62,8],[34,13],[6,16],[-22,14],[-50,10]];bands.forEach(([la,n],bi)=>{for(let i=0;i<n;i++){if((i*7+bi*3)%5===0)continue;const w=360/n*.74,a0=i*360/n+bi*11;for(let v=0;v<=3;v++)for(let u=0;u<=4;u++){const a=(a0+w*u/4)*Math.PI/180,b=(90-la-21*(.5-v/3))*Math.PI/180;tp.push(Math.sin(b)*Math.sin(a),Math.cos(b),Math.sin(b)*Math.cos(a));tu.push(u/4,v/3)}const o=tp.length/3-20;for(let v=0;v<3;v++)for(let u=0;u<4;u++){const p=o+v*5+u;tt.push(p,p+5,p+1,p+1,p+5,p+6)}}});T.mesh=[{fl:0x4000,tri:tt,pos:tp,uv0:tu}];
  BALL=[J(-1,[]),J(0,[]),J(1,[D(earthTex(),1,1,4,5)]),J(1,[T])]}
 BALL[0].r=[.32,0,-.36];BALL[2].r=[0,turn,0];BALL[3].r=[0,-turn*1.6,0];BALL[3].s=[.985,.985,.985];BALL[2].d[0].dif=[255*dim,255*dim,255*dim];BALL[2].d[0].amb=[200*dim,205*dim,235*dim];BALL[3].d[0].al=tiles;BALL[3].d[0].dif=[150,200,255];
 const s=r*PX;HSD.setFog(false);HSD.draw(BALL,{f:0,t:[wx(x),wy(y),0],s:[s,s,s]});HSD.setFog(true)}
// your PC: Tournament's own screen frame in small, you on it
function pc(x,y,lit){const s=.19,w=57,h=43;rects(-1,[[x-9,y+36,x+9,y+52]],[.18,.16,.2,1]);rects(-1,[[x-24,y+51,x+24,y+55]],[.32,.29,.36,1]);rects(-1,[[x-w+1,y-h+3,x+w-1,y+h-3]],[.02,.05,.2,1]);
 const T=S1.models[5].flatMap(j=>j.d).find(d=>d.tex.length).tex[0].im,o=((G.tk||0)%120)/120;for(let i=-1;i<4;i++)for(let j=0;j<4;j++){const X=x-w+12+(i+o)*24,Y=y-h+11+j*18,X0=Math.max(X,x-w+11),X1=Math.min(X+20,x+w-11);if(X1>X0)rects(T,[[X0,Y,X1,Y+14,(X0-X)/20,0,(X1-X)/20,1]],[.25,.45,1,.4],{rgb:1})}
 const me=seen(G.group[0]&&G.group.find(g=>g.local===1)||{n:ME,local:1,pr:0});if(me.c>=0)face(me,x,y+3,.62,false);else{const g=.5+.5*Math.sin((G.tk||0)*.05);blob(glowTex(),x,y+3,34,[.45,.7,1,.3+.15*g],1);logo(x,y+3,46,[0,0,0,.55]);logo(x,y+2,45)}HSD.draw(S1.models[4],{f:20,s:[s,s,1],t:[wx(x),wy(y),0],tint:[2.1,2.1,2.3,1],hide:new Set([6,11,12,13,14,15,16,17])});return me}
MW.connect=m=>{const st=m.st,q=m.q,ok=modal(70,86,570,409,["","CONNECTING","CONNECTED","REFUSED","CONNECTION FAILED"][st],"");
 if(ok){if(!m.create)TC("CODE  "+m.code,420,98,.42,.46,{bw:138,al:2,col:RGB.gold});
  const px=150,gx=482,gy=204,gr=60,zz=[[100,85],[135,60],[165,110],[200,52],[235,116],[270,56],[305,112],[340,62],[375,108],[410,68],[456,85]].map(([x,y])=>[216+(x-100)*200/356,gy+(y-85)*1.05]);
  // the line starts behind the TV and ends behind the globe
  const Z=[[px+18,gy],...zz,[gx-22,gy]],Lx=lineSet(Z,150,gy),ice=[.8,.93,1,1],turn=.6+((G.tk||0)-(m.tk0===undefined?m.tk0=G.tk||0:m.tk0))*Math.PI*2/5400;
  const S=(t,c,f,a)=>strip(Lx,Lx[t],c,f,a),lit=(c,f,k,g)=>{S("glow",[c[0],c[1],c[2],k===undefined?1:k],g||f,1);S("core",c,f);S("hot",[1,1,1,.95],f)};
  const runner=(x,y,a,ang)=>{blob(glowTex(),x,y,26,[.4,.7,1,.85*a],1);blob(discTex(),x,y,13.5,[.75,.9,1,a]);if(sk(me.c,me.k)>=0)stockTurn(me.c,me.k,x,y,18,a,ang||0);else blob(glowTex(),x,y,9,[1,1,1,a])};
  const me=seen(G.group.find(g=>g.local===1)||{n:ME,local:1,pr:0}),N=60,hum=.9+.1*Math.sin(q*.21);
  // farthest back: the two lights and the pulses
  blob(glowTex(),px,gy-4,92,[.25,.5,1,st<3?.3:.18],1);blob(glowTex(),gx,gy,gr*1.75,st===2?[.45,.75,1,.75]:st===1?[.2,.45,1,.55]:[.2,.3,.6,.22],1);
  if(st===1&&q>=N){const h=(q%N)/N;blob(ringTex(),gx,gy,gr*(1.08+.36*ease(h)),[.45,.72,1,.6*(1-h)],1)}if(st===2)for(let k=0;k<2;k++){const h=((q+k*42)%84)/84;blob(ringTex(),gx,gy,gr*(1.08+.75*h),[.7,.88,1,1-h],1)}
  // then the line and what runs on it
  if(st===1){S("track",[1,1,1],()=>1);const p=(q%N)/N,h=along(Z,p),h2=q>=N?460+p*290:1e4,tr1=(H,x)=>x>H?0:Math.pow(1-Math.min(1,(H-x)/88),1.6),f=x=>Math.max(tr1(h[0],x),tr1(h2,x));lit([.34,.62,1],f,.95,x=>Math.max(Math.pow(1-Math.min(1,Math.abs(h[0]-6-x)/(x>h[0]-6?26:94)),1.7),tr1(h2,x)));runner(h[0],h[1],1)}
  else if(st===2){S("track",[1,1,1],()=>1);const w=smooth(0,16,q);lit([.55,.82,1],x=>w,hum);const g=150+smooth(0,34,q)*330;S("glow",[1,.8,.25],x=>Math.exp(-Math.pow((x-g)/26,2))*(q<40?1:0),1);S("core",[1,.86,.4],x=>Math.exp(-Math.pow((x-g)/20,2))*(q<40?1:0),1)}
  else if(st===3){S("track",[1,1,1],()=>1);const in3=smooth(0,18,q);lit([.36,.58,1],x=>(1-smooth(330,408,x))*in3,.8*hum);const q3=q-51,heat=q3<0?.55:.55+.45*Math.pow(1-((q3+28)%72)/72,2);S("glow",[1,.22,.2],x=>smooth(338,412,x)*in3,1);S("core",[1,.36,.32],x=>smooth(338,412,x)*heat*in3);
   const k=q3<0?0:(q3%72)/72,b=q3<0?-.855*(1-q/51):k<.42?-.17*smooth(0,.42,k):k<.6?-.17+.17*Math.pow((k-.42)/.18,2):-.03*Math.sin((k-.6)/.4*Math.PI);runner(...along(Z,.855+b),1);
   if(k>.58&&k<.78){const h=(k-.58)/.2,e=along(Z,.88);blob(sparkTex(),e[0]+3,e[1],10+9*h,[1,.75,.4,1-h],1);for(let i=0;i<3;i++)arc(e[0]+3,e[1],2.2+i*1.1,13+8*h,i+(q>>2),1-h)}}
  else{const g=along(Z,.5),L0=g[0]-9,R0=g[0]+9,open_=smooth(0,12,q),on4=smooth(0,18,q),hole=x=>1-open_*(1-(x<g[0]?1-smooth(L0-6,L0+2,x):smooth(R0-2,R0+6,x))),fl=.72+.28*Math.abs(Math.sin(q*.37)*Math.sin(q*.13+1));S("track",[1,1,1],hole);
   // the live side dims towards the break and flickers; the far side has a last faint trace
   lit([.36,.58,1],x=>(1-smooth(L0-46,L0+1,x)*.55)*(1-smooth(L0-5,L0+2,x))*fl*on4,.85,x=>(1-smooth(L0-52,L0+12,x))*fl*on4);S("glow",[.3,.5,1,.25*fl*on4],x=>smooth(R0-14,R0+20,x)*(1-smooth(R0+20,R0+80,x)),1);
   const f4=fall4(Z,L0,q),yAt=X=>{for(let i=1;i<Z.length;i++)if(X<=Z[i][0])return Z[i-1][1]+(Z[i][1]-Z[i-1][1])*(X-Z[i-1][0])/(Z[i][0]-Z[i-1][0]);return gy},A=[L0,yAt(L0)],B=[R0,yAt(R0)],z=q>>2,c=f4.t>=0?f4.t%58:99;blob(glowTex(),A[0],A[1],15,[.5,.75,1,.75*fl*on4],1);blob(glowTex(),B[0],B[1],10,[.4,.6,1,.35*fl*on4],1);
   if(c<22){const a=1-c/22;for(let i=0;i<4;i++)arc(A[0],A[1],-1.9+i*1.05+(z%3)*.3,11+(z*7+i*5)%9,z+i,a);if(c<9)arc(A[0],A[1],Math.atan2(B[1]-A[1],B[0]-A[0]),Math.hypot(B[0]-A[0],B[1]-A[1]),z+9,a);blob(sparkTex(),A[0],A[1],7+c*.35,[.75,.9,1,a],1)}
   if(f4.a>0)runner(f4.x,f4.y,f4.a,f4.r)}
  // in front of it: the TV and the globe
  pc(px,gy-4,0);globe(gx,gy,gr,turn,st>2?.42:1,st===1?.62+.12*Math.sin(q*.026):st===2?.85:.12);
  blob(ringTex(),gx,gy,gr*1.1,st===2?[.9,.97,1,1]:st===3?[.9,.2,.2,1]:st===4?[.3,.33,.45,1]:[.35,.6,1,1]);if(st<3)rects(glowTex(),[[gx-40,gy-50,gx+8,gy-20]],[1,1,1,.5],{rgb:1,add:1});
  if(st===2){const u=Math.min(1,q/9),b=17*(u<1?1.5-.5*u:1);blob(discTex(),gx+44,gy-42,b+4,[0,0,0,u]);blob(discTex(),gx+44,gy-42,b,[1,.8,.2,u]);const k=Math.max(0,Math.min(1,(q-6)/14)),C=[[gx+36,gy-42],[gx+42,gy-35],[gx+53,gy-49]];ribbon(C,8,[0,0,0,1],0,k);ribbon(C,5,[1,1,1,1],0,k)}
  else if(st===3){const bx=415;blob(glowTex(),bx,gy,44,[1,.15,.12,.35],1);rects(-1,[[bx-9,gy-46,bx+9,gy+46]],[0,0,0,1]);rects(-1,[[bx-7,gy-44,bx+7,gy+44]],[.62,.1,.14,1]);nineT(S4.models[12][15].d[0].tex[0].im,bx-9,gy-46,bx+9,gy+46,4.9,.6,[1,.4,.4,1]);const u=Math.min(1,q/8),z=26*(u<1?2.2-1.2*u:1);rects(S4.models[12][13].d[0].tex[0].im,[[gx-z*1.25,gy-z*1.25,gx+z*1.25,gy+z*1.25]],[1,1,1,u],{rgb:1})}
  else if(st===4)TC("?",gx-40,gy-1,1.7,1.9,{bw:80,al:1,col:[.85,.9,1,1]});
  TC(m.create&&st===1?"YOUR LOBBY":"THIS PC",px-60,gy+66,.33,.38,{bw:120,al:1,col:RGB.grey});TC("ONLINE",gx-60,gy+79,.36,.42,{bw:120,al:1,col:st===2?ice:st===3?[1,.55,.55,1]:st===4?RGB.dim:[.62,.77,1,1]});
  const say=["","Connecting to the lobby...","Connected!","The lobby said no","Couldn't reach the lobby"][st];TC(say,90,311,.8,.86,{bw:460,al:1,fit:1,col:st===2?RGB.gold:st>2?[1,.42,.42,1]:RGB.w});
  const sub=st===1?m.create?"Making your lobby. It opens as soon as YouGame answers.":"You'll be in as soon as the lobby answers.":st===2?"Entering "+G.set.name+" - "+(m.create?1:12)+(m.create?" player.":" players."):st===3?"No lobby with the code "+m.code+".":"No answer from the lobby after 20 seconds.";TC(sub,90,336,.4,.46,{bw:460,al:1,fit:1,col:[.8,.8,.88,1]});
  if(st<3){const n=["Find the lobby","Join","Ready"],w=n.map(s=>SIS.width(s,{sc:[.38,.44]})+38);let x=320-w.reduce((a,b)=>a+b,0)/2;const done=st===2?3:q>90?1:0;n.forEach((s,i)=>{const d=i<done,now=i===done;if(now)HSD.draw(S1.models[1],{f:G.ring,t:[wx(x+9)-RCX*.5,wy(371)-RCY*.5,.1],s:[.5,.5,1]});else{blob(discTex(),x+9,371,8,d?[1,.8,.25,1]:[.28,.27,.34,1]);if(d)ribbon([[x+5,371],[x+8.5,374.5],[x+14,367]],3.4,[.1,.06,0,1])}TC(s,x+22,370.6,.38,.44,{col:d?RGB.gold:now?RGB.w:RGB.dim});x+=w[i]})}
  else{const t=S4.models[12][15].d[0].tex[0].im;rects(-1,[[112,354,528,396]],[0,0,0,.6]);nineT(t,110,352,530,398,4.9,.6,[.45,.45,.5,1]);(st===3?["It can also be full or closed to joining,","or its owner removed you."]:["Check this PC's internet connection, then try again.","If it keeps failing, the lobby server may be down."]).forEach((s,i)=>TC(s,118,366+i*17,.38,.43,{bw:404,al:1,fit:1,col:[.78,.78,.85,1]}))}}
 return[["","Please wait.","Welcome!","You can't join that lobby.","No connection."][st],st===1?[["B","Cancel"]]:st===2?[["A","Enter now"]]:st===3?[["A",m.create?"Change the lobby":"Enter another code"],["B","Back"]]:[["A","Try again"],["B","Back"]]]};
// the icon in "No answer": out from behind the TV, along the line at one speed to where it ends, then on through the air
// with the speed it left with (gravity from the first frame off, the sideways part dying away), turning as it falls
function fall4(Z,xb,q){const V=1/112;if(!Z.pb){let a=0,b=1;for(let i=0;i<40;i++){const m=(a+b)/2;along(Z,m)[0]<xb?a=m:b=m}Z.pb=a}const T=Z.pb/V,n=q%Math.ceil(T+104),t=n-T;if(t<0){const p=along(Z,n*V);return{x:p[0],y:p[1],a:1,r:0,t:-1}}
 const e=along(Z,Z.pb),d=along(Z,Z.pb-V),vx=e[0]-d[0],vy=e[1]-d[1],D=11;return{x:e[0]+vx*D*(1-Math.exp(-t/D)),y:e[1]+vy*t+.5*.2*t*t,a:1-smooth(44,72,t),r:.0016*t*t,t:Math.floor(t)}}
const RCX=19.4,RCY=0;
function connect(o){open("connect",Object.assign({st:1,q:0,res:2,code:L.code},o))}
function tickConnect(m){m.q++;if(m.st===1&&m.q>=180){m.st=m.res;m.q=0}else if(m.st===2&&m.q>66+18){const f=m.then;G.ms=[];f()}}
// ---- the colour page: presets, the three lines, Done
const presetOf=d=>d.col?PAL.findIndex(p=>p[0]===colName(d)):-1;
function colStep(d,lr){let p=presetOf(d);if(!d.col)p=-1;else if(p<0)p=lr>0?-1:10;p+=lr;if(p<-1)p=9;if(p>9)p=-1;d.col=p<0?null:PAL[p].slice(1)}
function chanStep(d,i,lr){d.col=d.col||[128,128,128];d.col[i]=Math.max(0,Math.min(255,d.col[i]+lr*(G.fast?32:5)))}
const RGBC=[[.95,.2,.2],[.2,.8,.32],[.22,.48,1]];
function chanBar(x0,x1,y,h,i,v){rects(-1,[[x0,y-h/2,x1,y+h/2]],[.04,.04,.07,1]);if(v<0)return;const c=RGBC[i],e=x0+1+(x1-x0-2)*v/255;for(let k=0;k<4;k++)rects(-1,[[x0+1,y-h/2+1+k*(h-2)/4,e,y-h/2+1+(k+1)*(h-2)/4]],[c[0],c[1],c[2],1].map((q,j)=>j<3?Math.min(1,q*[1.15,1,.82,.62][k]+[.15,.05,0,0][k]):1));rects(-1,[[e-1.5,y-h/2-2.5,e+1.5,y+h/2+2.5]],[1,1,1,1])}
function steps3(at){const S=["Name","Tag","Character","Colour","Rumble"];let x=RX1+2-S.reduce((w,s)=>w+36+SIS.width(s,{sc:[.36,.42]}),0);S.forEach((s,i)=>{const d=i<at,n=i===at;blob(discTex(),x+7,98,7.5,d?[1,.8,.25,1]:n?[1,.55,.1,1]:[.28,.27,.34,1]);TC(String(i+1),x,97.7,.32,.36,{bw:14,al:1,col:d||n?[.08,.04,0,1]:RGB.grey});TC(s,x+18,98,.36,.42,{col:n?RGB.w:d?RGB.gold:RGB.grey});x+=22+SIS.width(s,{sc:[.36,.42]})+14})}
function preview(d,x,y){const c=d.col?f3(d.col):PORT[0],t=S4.models[12][15].d[0].tex[0].im;TC("EVERYONE SEES",x-90,y,.31,.35,{bw:180,al:1,col:RGB.grey});const l=Math.max(c[0],c[1],c[2]),k=l<160/255&&d.col?160/255/Math.max(.02,l):1,sh=l<.02?[.63,.63,.63]:c.map?c.slice(0,3).map(v=>Math.min(1,v*k)):c;blob(discTex(),x,y+54,42,[sh[0],sh[1],sh[2],.9]);if(d.c>=0)face(d,x,y+54,.88,false);else logo(x,y+54,52);TC("Shield",x-60,y+104,.32,.37,{bw:120,al:1,col:RGB.grey});
 rects(-1,[[x-64,y+118,x+64,y+144]],[c[0]*.65,c[1]*.65,c[2]*.65,1]);nineT(t,x-66,y+116,x+66,y+146,4.9,.6,[c[0],c[1],c[2],1]);TM(d.n||"Player",x-58,y+131,.48,.55,{bw:116,al:1,fit:1});TC("Port colour",x-60,y+157,.32,.37,{bw:120,al:1,col:RGB.grey});
 if(d.c>=0){emblem(d.c,x,y+204,1.4,[c[0],c[1],c[2],1]);for(let i=0;i<4;i++)stock(d.c,d.k,x-40+i*20,y+178,17)}TC("0%",x-60,y+205,.95,1.05,{bw:120,al:1});TC(d.col?k>1?"Lightened for the shield":"Emblem behind the percent":"None: the port's colours",x-90,y+248,.32,.37,{bw:180,al:1,col:RGB.grey})}
// ---- rumble, from Melee's own screen (Options > Rumble, mnvibration.c): MenMainCtlVi, joint 1 the controller (it rattles, frames
// ---- 0-14 round, while rumble is on), 2 the OFF / ON block (frames 0 / 1), 3 the controller's number. The profile's colour is the port's there
const buzzes=d=>d.rb!==0;
function turnRumble(m){m.d.rb=buzzes(m.d)?0:1;m.tg=m.t;if(window.buzz)buzz(m.g.ctl||1,m.d.rb)}
function rumblePad(m,x,y,s){const d=m.d,on=buzzes(d),M=D.scenes.vi.models.MenMainCtlVi_Top,c=d.col?f3(d.col):PORT[(m.g.ctl||1)-1],l=Math.max(c[0],c[1],c[2]),k=l<160/255?160/255/Math.max(.02,l):1,
  C=l<.02?[160,160,160]:[0,1,2].map(i=>Math.min(255,c[i]*k*255)),q=M.map((j,i)=>i!==1?j:Object.assign({},j,{d:[Object.assign({},j.d[0],{an:null,dif:[...C,255]})]}));
  HSD.draw(q,{f:0,t:[wx(x),wy(y),.1],s:[s,s,1],jf:{1:on?m.t%15:0,2:m.tg!==undefined&&m.t-m.tg<2?20:on?1:0,3:m.g.ctl||20}})}
MW.rumble=m=>{const d=m.d;if(modal(LX0,86,RX1,438,m.walk?"NEW PROFILE":"RUMBLE - "+who(m))){if(m.walk)steps3(4);
 const im=D.w.CONTROLLER,t=HSD.tex[im],w=t.w*.86;rects(im,[[148-w/2,117,148+w/2,131]],[.62,.62,.66,1],{rgb:1});rects(-1,[[72,136,224,396]],[.03,.03,.06,.9]);nine(70,134,226,398,[.62,.62,.66,1]);rumblePad(m,148,214,2.4);
 rows(240,572,170,30,.86,[{n:"Rumble",v:buzzes(d)?"On":"Off",ar:1}],m.cur===0?0:-1,0,1,132);
 TC("Your controller rumbles while you play as",244,206,.4,.45,{bw:320,fit:1,col:[.78,.78,.85,1]});TC("this profile, whichever controller you use.",244,222,.4,.45,{bw:320,fit:1,col:[.78,.78,.85,1]});
 rows(240,572,352,30,.86,[{n:m.walk?"Save profile":"Done",g:1}],m.cur===1?0:-1,0,1)}
 return["Turn the Rumble feature on or off.",[["A",m.cur===0?"On / Off":m.walk?"Save":"Done"],["START",m.walk?"Save":"Done"],["B","Back"]]]};
MW.colour=m=>{const d=m.d;if(modal(LX0,86,RX1,438,m.walk?"NEW PROFILE":"COLOUR - "+who(m))){if(m.walk)steps3(3);
 TC("One colour for your shield, your port and the emblem",70,123,.38,.43,{bw:340,fit:1,col:[.78,.78,.85,1]});TC("behind your percent. Everyone sees it.",70,138,.38,.43,{bw:340,col:[.78,.78,.85,1]});
 TC("PRESETS",70,159,.31,.35,{col:RGB.grey});const p=d.col?presetOf(d):-1,t=S4.models[12][15].d[0].tex[0].im;for(let i=-1;i<10;i++){const x=70+(i+1)*31,y=170,c=i<0?null:f3(PAL[i].slice(1)),on=i<0?!d.col:i===p;if(c){rects(-1,[[x,y,x+26,y+26]],[c[0],c[1],c[2],1]);rects(-1,[[x+1,y+1,x+25,y+9]],[1,1,1,.22]);rects(-1,[[x+1,y+18,x+25,y+25]],[0,0,0,.2])}else{rects(-1,[[x,y,x+26,y+26]],[.05,.05,.08,1]);ribbon([[x+4,y+22],[x+22,y+4]],5,[.9,.2,.2,1])}nineT(t,x-1.5,y-1.5,x+27.5,y+27.5,4.9,.6,on?[1,1,1,1]:[.4,.4,.45,1]);if(on){if(m.cur===0)cursor(wx(x+13),wy(y+13),31*PX,31*PX);else nineT(t,x-3.5,y-3.5,x+29.5,y+29.5,4.9,.6,[1,.8,.3,1])}}
 TC(d.col?p<0?"Custom":PAL[p][0]:"None: the port's colours",70,209,.42,.48,{col:m.cur===0?RGB.gold:RGB.w});
 ["Red","Green","Blue"].forEach((n,i)=>{const y=239+i*36,sel=m.cur===i+1,v=d.col?d.col[i]:-1;plate(66,y,350,.86,sel,[72,280]);TM(n,84,y,.48,.54,{bw:43,fit:1});chanBar(66+80,66+272,y,11,i,v);arrows(66+72,66+280,y,sel,sel&&G.al>0,sel&&G.ar>0);TC(v<0?"-":String(v),66+290,y+.45,.44,.5,{bw:32,al:1})});
 rows(66,416,352,30,.86,[{n:m.walk?"Next":"Done",g:1}],m.cur===4?0:-1,0,1);preview(d,498,124);TC("Hold L or R: bigger steps",70,386,.33,.38,{col:RGB.grey})}
 return["Choose your colour.",[["A",m.cur===4&&!m.walk?"Done":"Next"],["START",m.walk?"Next":"Done"],["B","Back"]]]};
// ---- the tag: Melee's saved name tags. It is put on the port whenever the profile is
const TAGS=["ANN","BOB","KIM","LU"],tagCur=d=>Math.max(0,1+TAGS.indexOf(d.tag));
function tagStep(d,lr){d.tag=TAGS[(tagCur(d)+lr+TAGS.length+1)%(TAGS.length+1)-1]||""}
MW.tag=m=>{const d=m.d,N=TAGS.length+2;if(modal(LX0,86,RX1,438,m.walk?"NEW PROFILE":"TAG - "+who(m))){if(m.walk)steps3(1);keep(m,8,N);
 rows(66,350,128,30,.86,[{n:"No tag"},...TAGS.map(n=>({n})),{n:"Name Entry",g:1}],m.cur,m.top,8);more(70,382,m.top,N-m.top-8);
 const c=d.col?f3(d.col):PORT[(m.g.ctl||1)-1],q=m.cur&&m.cur<=TAGS.length?TAGS[m.cur-1]:d.n||"Player",w=170*136/188+8,x=462-w/2,x1=portrait(d.c,d.k,x,122,170,c);
 rects(-1,[[x+10,272,x1-10,292]],[.05,.05,.08,1]);nine(x+8,270,x1-8,294,[.75,.75,.8,1]);TM(q,x+14,282,.5,.56,{bw:x1-x-28,al:1,fit:1});
 TC(m.cur>TAGS.length?"Make a new tag.":m.cur?"Your port has this tag as soon as":"Your port shows the profile's name.",364,322,.4,.45,{bw:206,al:1,fit:1,col:[.78,.78,.85,1]});if(m.cur&&m.cur<=TAGS.length)TC("you sit down with this profile.",364,338,.4,.45,{bw:206,al:1,fit:1,col:[.78,.78,.85,1]})}
 return["Choose a name tag.",[["A",m.walk?"Next":"Choose"],["B","Back"]]]};
// ---- the character step: the select's grid, then the pick on its door in its costume, with every costume's stock icon
MW.chars=m=>{const d=m.d;if(modal(LX0,86,RX1,438,m.walk?"NEW PROFILE":"CHARACTER - "+who(m))){if(m.walk)steps3(2);const W=512*PX,top=wy(114),ch=4.75,cw=W/9;grid(0,top-ch*1.5,W,ch*3,9,3);GRID.forEach((q,i)=>{const x=-W/2+cw*(i%9+.5),y=top-ch*((i/9|0)+.5);if(q<0){TC("No",wxInv(x)-28,wY(y)-7,.36,.42,{bw:56,al:1,col:RGB.grey});TC("default",wxInv(x)-28,wY(y)+7,.36,.42,{bw:56,al:1,col:RGB.grey})}else face({c:q,k:0},wxInv(x),wY(y),.7,false)});const i=m.cur;cursor(-W/2+cw*(i%9+.5),top-ch*((i/9|0)+.5),cw,ch);
 const q=GRID[i],c=d.col?f3(d.col):PORT[(m.g.ctl||1)-1];if(q>=0){const x=portrait(q,d.k,74,267,124,c)+18;TC(CN[q],x,287,.78,.86,{bw:560-x,fit:1});stock(q,d.k,x,317,24);TC("Costume "+(d.k+1)+" of "+CK[q],x+32,316.5,.46,.52,{col:[.8,.8,.88,1]});
  for(let k=0;k<CK[q];k++){const X=x+6+k*38,Y=358;rects(-1,[[X-4,Y-15,X+28,Y+15]],k===d.k?[c[0]*.5,c[1]*.5,c[2]*.5,1]:[.05,.05,.08,1]);nineT(S4.models[12][15].d[0].tex[0].im,X-5,Y-16,X+29,Y+16,4.9,.6,k===d.k?[1,1,1,1]:[.4,.4,.45,1]);stock(q,k,X,Y,24,k===d.k?1:.72);if(k===d.k)cursor(wx(X+12),wy(Y),35*PX,33*PX)}}
 else{logo(320,302,72);TC("No default character",74,346,.6,.68,{bw:492,al:1});TC("You pick each time.",74,368,.44,.5,{bw:492,al:1,col:RGB.grey})}}
 return["Choose a character.",[["A","Choose"],["X / Y","Costume"],["B","Back"]]]};
function drawModal(){const m=top_();if(!m)return false;const[h,b]=MW[m.k](m);const q=G.box&&G.box.kind==="ask"?G.box.h:G.note?G.note.s:h||G.set.name;TC(q,124.5,58.5,.8,.789,{bw:391,al:1,fit:1});if(G.box&&G.box.kind==="ask")bars([["A","Choose"],["B","Back"]]);else bars(b);return true}
// ---- presses in the windows
function addGuest(){const g=G.group;if(g.length>=4||g.filter(m=>m.local).length>=4){note("Your group is full: four players at most.");return}const ctl=[2,3,4].find(k=>!g.some(m=>m.ctl===k));G.ms=G.ms.filter(m=>m.k!=="invite");open("profile",{g:{n:"",local:2,ctl,pr:-1},fresh:1,cur:1})}
function seat(m){const g=m.g,p=PR[g.pr];if(!p)return;if(g.local===1)return;const old=pl(g.n);if(m.fresh){if(G.group.length>=4){note("Your group is full: four players at most.");return}let n=p.n;while(pl(n))n+="2";g.n=n;G.group.push(g);L.players.push({n,c:Math.max(0,p.c),k:p.k,guest:ME});m.fresh=0;note(n+" joined as a guest.")}else if(old){old.c=Math.max(0,p.c);old.k=p.k}}
function sync(g){const p=PR[g.pr],q=pl(g.n);if(p&&q&&p.c>=0){q.c=p.c;q.k=p.k}}
function nameIt(m,v,walk){const at=G.scr==="keys"?G.at:G.scr,back=()=>go(at);G.at=at;openKeys(walk?"Name the new profile.":"Name the profile.",v,12,s=>{if(!s){note("Type a name first.");return}m.d.n=s;go(at);if(walk)open("tag",{d:m.d,g:m.g,walk:1,cur:tagCur(m.d)})},()=>{if(walk)close();back()})}
function newProfile(m){const d={n:"",c:2,k:0,col:PAL[1].slice(1)};open("edit",{d,g:m.g,walk:1,at:-1,cur:3,from:m});nameIt(top_(),"",true)}
function saveProfile(m){if(m.at<0)PR.push(m.d);else PR[m.at]=m.d;close();const P=top_();if(P&&P.k==="profile"){if(m.at<0){P.g.pr=PR.length-1;P.cur=0;const fr=P.fresh;seat(P);if(fr){close();return}}sync(P.g)}}
function removeGuest(g){const gn=nm(g.n);G.box={kind:"ask",h:"Remove "+nm(g.n)+"?",sel:1,yes:()=>{G.group=G.group.filter(m=>m!==g);drop(g.n);G.gc=Math.min(G.gc,cells()-1);note(gn+" left the group.")}}}
function drop(n){L.players=L.players.filter(p=>p.n!==n);L.rooms.forEach(r=>{r.p=r.p.map(p=>p===n?0:p);r.q=(r.q||[]).filter(p=>p!==n)});L.rooms=L.rooms.filter(r=>r.p.some(p=>p));G.pl=Math.min(G.pl,others().length-1)}
function invite(n){const p=pl(n);if(p.st==="Invited"){note(n+" has your invitation.");return}p.st0=p.st;p.st="Invited";note("Invited "+n+" to your group.");p.iv=260}
const step=(v,d,lo,hi)=>v+d>hi?lo:v+d<lo?hi:v+d;
function pressModal(b){const m=top_(),up=b==="up",dn=b==="down",lf=b==="left",rt=b==="right",ud=up?-1:dn?1:0,lr=lf?-1:rt?1:0;if(m.t<9)return;if(lr){if(rt)G.ar=5;else G.al=5}
 const mv=N=>{if(ud){m.cur=(m.cur+ud+N)%N;G.pul=10}};
 if(m.k==="music"){mv(SONGS.length);if(lr)m.cur=Math.max(0,Math.min(SONGS.length-1,m.cur+lr*10));if(b==="y")m.play=m.play===m.cur?-1:m.cur;if(b==="a"){G.set.mu=m.cur;close()}else if(b==="b")close()}
 else if(m.k==="room"){const N=NR.length,r=()=>NR[m.cur];if(ud){do m.cur=(m.cur+ud+N)%N;while(r()[0]==="h");G.pul=10}const[k,,o]=r(),d=m.d;if(lr&&o)d[k]=typeof o[0]==="number"?step(d[k],lr,o[0],o[1]):step(d[k],lr,0,o.length-1);
  const go1=()=>{const f=picks().length;if(d.pt<f){note("Your group needs more ports than that.");return}close();openPort({n:d.name,r:(d.tb?"Teams  ":"")+(d.set?["","Best of 3","Best of 5","First to 5","First to 10","Best of 7"][d.set]:d.mode===1?"Stock "+d.st+(d.tm?"  "+d.tm+":00":""):["Time","","Coin","Bonus"][d.mode]+(d.mode===3?"":"  "+(d.tm||2)+":00")),play:0,p:Array(d.pt).fill(0),size:d.pt,tm:d.tb,fresh:1})};
  if(b==="b")close();else if(b==="start")go1();else if(b==="a"){if(k==="name")openKeys("Name the room.",d.name,16,v=>{d.name=v||d.name;go("lobby")},()=>go("lobby"));else if(k==="rs")open("stages",{d});else if(k==="next")go1();else{do m.cur++;while(r()[0]==="h");G.pul=10}}}
 else if(m.k==="stages"){if(ud)m.cur=Math.max(0,Math.min(28,m.cur+ud*2));if(lr)m.cur=Math.max(0,Math.min(28,m.cur+lr));if(b==="a"){m.d.rs[m.cur]^=1;if(!m.d.rs.some(x=>x))m.d.rs[m.cur]=1}else if(b==="b")close()}
 else if(m.k==="invite"){const I=G.scr==="main"?[]:invitees();if(I.length)mv(I.length);if(b==="b")close();else if(b==="start")addGuest();else if(b==="a"&&I[m.cur]){const n=I[m.cur].n;if(I[m.cur].st!=="Invited")close();invite(n)}}
 else if(m.k==="player"){mv(m.o.length);if(b==="b")close();else if(b==="a"){close();if(m.o[m.cur][0]==="I")invite(m.n);else kick(m.n)}}
 else if(m.k==="invited"){if(ud||lr)m.cur^=1;if(b==="a"||b==="b"){close();if(b==="a"&&m.cur===0){G.group.forEach(g=>g.lead=0);G.group.unshift({n:m.n,lead:1,col:(pl(m.n)||{}).col});note("You joined "+m.n+"'s group.")}}}
 else if(m.k==="profile"){const O=PR.map((p,i)=>i).filter(i=>i!==m.g.pr);if(ud)mv(O.length+2);if(rt&&m.cur===0)m.cur=1;if(lf)m.cur=0;const cur=prof(m.g);
  if(b==="b")close();else if(b==="y"){const i=m.cur===0?m.g.pr:O[m.cur-1];if(PR[i]===undefined)return;if(G.group.some(g=>g.local&&g.pr===i)){note("That profile is in use.");return}G.box={kind:"ask",h:"Delete "+PR[i].n+"?",sel:1,yes:()=>{const u=G.group.map(g=>PR[g.pr]),mine=cur;PR.splice(i,1);G.group.forEach((g,k)=>{if(g.local)g.pr=PR.indexOf(u[k])});if(m.fresh)m.g.pr=mine?PR.indexOf(mine):-1;m.cur=0}}}
  else if(b==="a"){if(m.cur===0&&cur)open("edit",{d:Object.assign({},cur,{col:cur.col&&cur.col.slice()}),g:m.g,at:m.g.pr});else if(m.cur===0||m.cur>O.length)newProfile(m);else{const i=O[m.cur-1];if(G.group.some(g=>g.local&&g!==m.g&&g.pr===i)){note("Another controller plays as "+PR[i].n+".");return}m.g.pr=i;const fr=m.fresh;seat(m);if(fr)close();else{m.cur=0;sync(m.g)}}}}
 else if(m.k==="tag"){const d=m.d,N=TAGS.length+2;mv(N);if(b==="b"){close();if(m.walk)nameIt(top_(),d.n,true)}else if(b==="a"||b==="start"){if(m.cur===N-1){note("Melee's Name Entry opens here.");return}d.tag=TAGS[m.cur-1]||"";close();if(m.walk)open("chars",{d,g:m.g,walk:1,cur:Math.max(0,GRID.indexOf(d.c))})}}
 else if(m.k==="edit"){const d=m.d;mv(10);if(lr){if(m.cur===1)tagStep(d,lr);if(m.cur===8)turnRumble(m);if(m.cur===3&&d.c>=0)d.k=step(d.k,lr,0,CK[d.c]-1);if(m.cur===4)colStep(d,lr);if(m.cur>4&&m.cur<8)chanStep(d,m.cur-5,lr)}
  if(b==="start"||b==="b"&&!m.walk||b==="a"&&m.cur===9)saveProfile(m);else if(b==="b")close();else if(b==="a"){if(m.cur===0)nameIt(m,d.n,false);else if(m.cur===1)open("tag",{d,g:m.g,cur:tagCur(d)});else if(m.cur===2)open("chars",{d,g:m.g,cur:Math.max(0,GRID.indexOf(d.c))});else if(m.cur===4)open("colour",{d,g:m.g});else if(m.cur===8)open("rumble",{d,g:m.g});else m.cur++}}
 else if(m.k==="colour"){const d=m.d;mv(5);if(lr){if(m.cur===0)colStep(d,lr);else if(m.cur<4)chanStep(d,m.cur-1,lr)}if(b==="start"||b==="a"&&m.cur===4){close();if(m.walk)open("rumble",{d,g:m.g,walk:1})}else if(b==="a")m.cur++;else if(b==="b"){close();if(m.walk)open("chars",{d,g:m.g,walk:1,cur:Math.max(0,GRID.indexOf(d.c))})}}
 else if(m.k==="rumble"){const d=m.d;mv(2);if(b==="start"||b==="a"&&m.cur===1){close();if(m.walk)saveProfile(top_())}else if(b==="a"||lr&&m.cur===0)turnRumble(m);else if(b==="b"){close();if(m.walk)open("colour",{d,g:m.g,walk:1})}}
 else if(m.k==="connect"){if(m.st===1){if(b==="b")close()}else if(m.st===2){if(b==="a"){const f=m.then;G.ms=[];f()}}else if(b==="b"){G.ms=[];go("main")}else if(b==="a"){if(m.st===3)close();else{m.st=1;m.q=0;m.res=2}}}
 else if(m.k==="chars"){const o=m.cur,d=m.d;if(lr)m.cur=(m.cur+lr+26)%26;if(ud)m.cur=Math.min(25,(m.cur+ud*9+27)%27);const q=GRID[m.cur];if(m.cur!==o){d.c=q;d.k=0}if(q>=0&&(b==="x"||b==="y"))d.k=step(d.k,b==="y"?1:-1,0,CK[q]-1);if(b==="a"||b==="start"){d.c=q;if(q<0)d.k=0;close();if(m.walk){d.col=d.col||PAL[0].slice(1);open("colour",{d,g:m.g,walk:1})}}else if(b==="b"){close();if(m.walk)open("tag",{d,g:m.g,walk:1,cur:tagCur(d)})}}}
function kick(n){G.box={kind:"ask",h:"Kick "+n+" from the lobby?",sel:1,yes:()=>{G.group=G.group.filter(m=>m.n!==n);if(!leader().n)G.group[0].lead=1;drop(n)}}}
// a second controller on the page plays the guest: START adds one or opens their profile, B asks to remove them
function guestPress(b,ctl){if(G.scr!=="lobby"&&G.scr!=="main"||G.box||!settled())return;const g=G.group.find(m=>m.ctl===ctl);if(top_()&&top_().k==="invite"&&!g){addGuest();return}if(G.ms.length)return pressModal(b);if(b==="start"){if(g)open("profile",{g});else addGuest()}else if(b==="b"&&g)removeGuest(g)}
function live(){if(G.ms.length){const m=top_();m.t++;if(m.k==="connect"&&m.t>9)tickConnect(m)}if(G.scr!=="lobby"||!settled())return;for(const p of L.players.slice())if(p.iv&&!--p.iv){p.st=p.st0||"";if(G.group.length<4&&!gm(p.n)&&leader().n===ME){G.group.push({n:p.n,col:p.col});note(p.n+" joined your group.")}}
 if(G.inv&&!G.ms.length&&!G.box&&!--G.inv&&pl("Kim")&&!gm("Kim"))open("invited",{n:"Kim"})}
// ---- ports: everyone of the group who needs one, this PC's by hand, the others by themselves
const picks=()=>{const l=leader().n===ME||G.group.length<2;return l?G.group.map(m=>m.n):G.group.filter(m=>m.local).map(m=>m.n)};
const hintsMain=()=>{if(G.focus!=="group")return[["A","Select"],["B","Back"]];const m=G.group[G.gc],h=[];if(!m)h.push(["A","Add player"]);else if(m.n===ME)h.push(["A","Profile"]);if(m&&m.local===2)h.push(["START","Profile"],["Y","Remove"]);else if(G.group.length<4)h.push(["START","Add guest"]);h.push(["B","Back"]);return h};
const hintsNow=()=>{const F=G.focus,m=G.group[G.gc],h=[];if(F==="btn")h.push(["A",["Create room","Settings","Copy code"][G.bi]]);else if(F==="rooms")h.push(["A","Join room"],["Y","Spectate"]);
 else if(F==="group"){if(!m)h.push(["A","Invite"]);else if(m.n===ME)h.push(["A","Profile"]);h.push(["START",m&&m.local===2?"Profile":"Add guest"]);if(G.group.some(q=>!q.local))h.push(["Y","Leave group"])}
 else{const q=whoAt(G.pl);if(q&&q.n!==ME)h.push(["A",leader().n===ME?G.host?"Invite or kick":"Invite":"Choose"])}if(G.set.chat!==1)h.push(["X","Chat"]);h.push(["B","Leave"]);return h};
// ---------------------------------------------------------------- one tick
function tick(){G.tk=(G.tk||0)+1;live();playRooms();if(G.scr==="port"&&settled()&&!G.full&&picker()&&!mine(picker())&&++G.auto>70)take(nextDoor());G.bg=G.bg>=800?0:G.bg+1;G.xA=(G.xA+1)%11;G.spin=((G.spin||0)+1)%601;G.t++;bezel();if(settled()){G.hdrT++;G.tab++;if(G.trayTo&&G.tray<5)G.tray++;G.win++;if(G.page===3)G.ttl++}else G.t=0;
 G.pul=G.pul>=19?10:G.pul+1;G.ring=G.ring>=100?0:G.ring+1;G.btn=G.btn>=19?0:G.btn+1;if(G.al)G.al--;if(G.ar)G.ar--;if(G.note&&!--G.note.t)G.note=null;
 if(G.scr==="port"&&settled())G.dst.forEach((d,i)=>{const[a,b]=ST[d.s];if(d.f<a)d.f=a;if(d.f<b)d.f++;else if(d.s==="open"&&d.q)d.s="drop";else if(d.s==="drop")d.s="by";else if(d.s==="by")d.f=60;if(d.s==="open"&&!d.q&&d.closed&&d.f>=30)d.s="out"});
 if(G.box&&G.box.t&&!--G.box.t){const f=G.box.then;G.box=null;f&&f()}
 if(G.wait&&!--G.wait){const f=G.wf;G.wf=null;f()}}
const note=s=>G.note={s,t:110};
const later=(n,f)=>{G.wait=n;G.wf=f};
function openCode(){G.kb={g:CD,code:1,r:0,c:0,v:"",b:["Paste","Delete","Join"],max:6,done:v=>{if(v.length<6){note("A code has 6 letters.");return}connect({code:v,then:()=>{L.code=v;G.host=false;G.set.mu=G.set.mu||4;crew(false);enter()}})},back:()=>go("main",{})};go("join")}
function openKeys(h,v,max,done,back){G.kb={g:KB,say:h,r:0,c:0,v,b:["Space","Delete","Done"],max,done,back};go("keys")}
function enter(){G.ms=[];G.box=null;G.gc=0;G.focus="btn";G.bi=0;G.room=0;G.rtop=0;G.pl=-1;G.ptop=0;go("lobby")}
function openPort(r){G.pr=r;G.dst=[0,1,2,3].map(i=>({s:"open",f:0,q:r.p[i]?pl(r.p[i]):null,closed:i>=r.size}));G.full=!G.dst.some(d=>!d.q&&!d.closed);G.need=picks();G.got=[];G.auto=0;G.port=nextDoor();go("port")}
const nextDoor=()=>G.dst.findIndex(d=>!d.q&&!d.closed),picker=()=>G.need[G.got.length],mine=n=>{const m=gm(n);return!m||m.local};
function take(i){const n=picker(),d=G.dst[i];d.q=pl(n);d.s="open";G.got.push(i);G.port=picker()?nextDoor():-1;G.auto=0;if(!picker())later(50,enterRoom)}
function enterRoom(){const r=G.pr,q=!G.full;G.box={kind:"msg",lines:[(q?"Entering ":"Next in line for ")+r.n+(q?"...":".")],t:60,then:()=>{const all=G.need;L.rooms.forEach(o=>{if(o!==r||q){o.p=o.p.map(p=>all.includes(p)?0:p);o.q=(o.q||[]).filter(p=>!all.includes(p))}});if(q)G.got.forEach((d,i)=>r.p[d]=all[i]);else(r.q=r.q||[]).push(ME);if(r.fresh){r.fresh=0;L.rooms.push(r)}L.rooms=L.rooms.filter(o=>o.p.some(p=>p));G.room=L.rooms.indexOf(r);G.rtop=Math.max(0,G.room-1);G.focus="rooms";go("lobby")}}}
function press(b,ch){if(G.wait||(G.box&&G.box.kind==="msg")||!settled())return;const s=G.scr,X=G.box;if(!X&&G.ms.length&&(s==="lobby"||s==="create"||s==="join"||s==="main"))return pressModal(b);const dn=b==="down",up=b==="up",lf=b==="left",rt=b==="right";
 if(X){if(up||dn)X.sel^=1;else if(b==="a"){G.box=null;if(X.sel===0)X.yes()}else if(b==="b")G.box=null;return}
 if(s==="main"&&G.focus==="group"){const m=G.group[G.gc];if(up){G.focus="rows";G.cur=1;G.pul=10}else if(lf){if(G.gc>0)G.gc--}else if(rt){if(G.gc<cells()-1)G.gc++}
  else if(b==="b"){G.focus="rows";G.pul=10}else if(b==="a"){if(!m)open("invite");else if(m.n===ME)open("profile",{g:m});else note("START on controller "+m.ctl+" changes "+nm(m.n)+"'s profile.")}
  else if(b==="start"){if(m&&m.local===2)open("profile",{g:m});else addGuest()}else if(b==="y"&&m&&m.local===2)removeGuest(m)}
 else if(s==="main"){if(up){if(G.cur>0)G.cur--;G.pul=10}else if(dn){if(G.cur<1)G.cur++;else G.focus="group";G.pul=10}else if(b==="start")addGuest();else if(b==="a"){if(G.cur===0){G.settings=false;go("create")}else openCode()}}
 else if(s==="create"){const N=6;if(up){G.cur=G.cur===0?6:G.cur>=6?5:G.cur-1;G.pul=10;G.btn=10}else if(dn){G.cur=G.cur>=6?0:G.cur+1;G.pul=10;G.btn=10}
  else if(lf||rt){if(G.cur>=6){G.cur=G.cur===6?7:6;G.btn=10}else{const d=rt?1:-1;if(rt)G.ar=5;else G.al=5;if(G.cur===1)G.set.p=(G.set.p-2+d+15)%15+2;if(G.cur===2)G.set.mk^=1;if(G.cur===3)G.set.rl^=1;if(G.cur===4)G.set.chat^=1;if(G.cur===5)G.set.mu=(G.set.mu+d+SONGS.length)%SONGS.length}}
  else if(b==="a"&&G.cur===0){const back=()=>{go("create")};openKeys("Name the lobby.",G.set.name,20,v=>{G.set.name=v||"Lobby";back()},back)}
  else if(b==="a"&&G.cur===7){G.set={p:16,mk:0,rl:0,chat:0,mu:0,name:L.name};G.cur=0}
  else if(b==="a"&&G.cur===5)open("music",{cur:G.set.mu,play:-1});else if(b==="start"||b==="a"&&G.cur===6){if(G.settings)enter();else connect({create:1,then:()=>{G.host=true;L.code="K7M2QX";crew(false);G.inv=0;enter()}})}
  else if(b==="a")G.cur++;else if(b==="b")G.settings?enter():go("main")}
 else if(s==="join"||s==="keys"){const k=G.kb,rows=k.g.length,cols=k.g[0].length,add=c=>{if(k.v.length<k.max)k.v+=c},del=()=>{if(k.v)k.v=k.v.slice(0,-1);else k.back()};
  if(up||dn){const o=k.r;k.r=(k.r+(dn?1:-1)+rows+1)%(rows+1);if(o<rows&&k.r===rows)k.c=Math.min(2,k.c*3/cols|0);else if(o===rows&&k.r<rows)k.c=Math.round((k.c+.5)*cols/3-.5)}
  else if(lf||rt){const n=k.r<rows?cols:3;k.c=(k.c+(rt?1:-1)+n)%n}
  else if(b==="b")del();else if(b==="start")k.done(k.v);else if(b==="y"&&k.code)k.v="K7M2QX";
  else if(b==="char"){if(k.code)ch=ch.toUpperCase();if(ch===" "?!k.code:k.g.some(r=>r.includes(ch)))add(ch)}
  else if(b==="a"){if(k.r<rows)k.g[k.r][k.c]&&add(k.g[k.r][k.c]);else if(k.c===2)k.done(k.v);else if(k.c===1)k.v=k.v.slice(0,-1);else if(k.code)k.v="K7M2QX";else add(" ")}}
 else if(s==="lobby"){const F=G.focus,N=L.rooms.length;
  if(b==="b")G.box={kind:"ask",h:"Leave the lobby?",sel:1,yes:()=>go("main")};
  else if(b==="x"){if(G.set.chat===1){note("Chat is off.");return}openKeys("Say something.","",40,v=>{if(v)L.chat.push([ME,v]);go("lobby")},()=>go("lobby"))}
  else if(b.startsWith("d")&&b.length===2){L.chat.push([ME,{du:"GG",dr:"One more?",dd:"BRB",dl:"GL HF"}[b]])}
  else if(b==="y"&&F==="group"){const o=G.group.filter(m=>!m.local);if(!o.length)note("Your group is you and this PC's guests.");else{G.group=G.group.filter(m=>m.local);G.group.forEach(m=>m.lead=m.n===ME?1:0);G.gc=0;note("You left the group.")}}
  else if(b==="y")note(F==="rooms"&&L.rooms[G.room]&&L.rooms[G.room].play?"Spectating comes later.":"Pick a room that is playing.");
  else if(b==="start"){const m=G.group[G.gc];if(F==="group"&&m&&m.local===2)open("profile",{g:m});else if(F==="group")addGuest()}
  else if(F==="players"){const O=others();if(up){if(G.pl>-1){G.pl--;if(G.pl>=0&&G.pl<G.ptop)G.ptop--}else G.focus="btn"}else if(dn){if(G.pl<O.length-1){G.pl++;if(G.pl>G.ptop+vp()-1)G.ptop++}}else if(lf){G.focus=G.pl-G.ptop>4||!N?"group":"rooms";G.gc=cells()-1;G.pul=10}
   else if(b==="a"){const q=whoAt(G.pl);if(!q||q.n===ME)return;const o=[];if(leader().n===ME&&G.group.length<4&&!q.guest&&!gm(q.n))o.push("Invite to group");if(G.host&&!q.guest)o.push("Kick from lobby");if(o.length===1&&o[0][0]==="K")kick(q.n);else if(o.length)open("player",{n:q.n,o,y:G.pl<0?126:150+(G.pl-G.ptop)*12.4});else note(gm(q.n)?q.n+" is in your group.":"Only the lobby's owner can kick.")}}
  else if(F==="rooms"){G.pul=10;if(up){if(G.room>0){G.room--;if(G.room<G.rtop)G.rtop--}else G.focus="btn"}else if(dn){if(G.room<N-1){G.room++;if(G.room>G.rtop+1)G.rtop++}else G.focus="group"}else if(rt)G.focus="players";else if(b==="a"){const r=L.rooms[G.room],f=r.size-r.p.filter(p=>p).length,need=picks().length;if(r.p.includes(ME)||(r.q||[]).includes(ME))note("You are in this room.");else if(need>1&&f<need)note("That room is full for your group.");else openPort(r)}}
  else if(F==="group"){if(up)G.focus=N?"rooms":"btn";else if(lf){if(G.gc>0)G.gc--}else if(rt){if(G.gc<cells()-1)G.gc++;else G.focus="players"}
   else if(b==="a"){const m=G.group[G.gc];if(!m){if(leader().n!==ME)note("Only your group's leader invites.");else open("invite")}else if(m.n===ME)open("profile",{g:m});else if(m.local)note("START on controller "+m.ctl+" changes "+nm(m.n)+"'s profile.")}}
  else{const bs=G.host?[0,1,2]:[0,2],k=bs.indexOf(G.bi);G.pul=10;if(dn)G.focus=N?"rooms":"group";else if(lf){if(k>0)G.bi=bs[k-1]}else if(rt){if(k<bs.length-1)G.bi=bs[k+1];else G.focus="players"}
   else if(b==="a"){if(G.bi===0){if(G.set.mk===1&&!G.host)note("Only the owner makes rooms.");else open("room",{d:newDraft(),cur:1})}else if(G.bi===1){G.settings=true;go("create")}else{try{navigator.clipboard.writeText(L.code).catch(()=>{})}catch(e){}note("The code is copied.")}}}}
 else if(s==="port"){const d=G.dst;if(G.full){if(b==="b")go("lobby");else if(b==="a"||b==="start")later(20,enterRoom);return}
  if(lf||rt){if(G.port>=0&&mine(picker()))do G.port=(G.port+(rt?1:3))%4;while(d[G.port].q||d[G.port].closed)}
  else if(b==="b"){if(G.got.length){const i=G.got.pop();d[i].q=null;d[i].s="open";d[i].f=30;G.port=i}else go("lobby")}
  else if((b==="a"||b==="start")&&G.port>=0&&mine(picker()))take(G.port)}}
function setJump(){if(window.onJump)onJump(G.scr)}

// ---------------------------------------------------------------- over the select
let pfDark=0,pfHands=0,pfLast={};   // pfLast: the profile each controller had, as the lobby remembers it
const pfMember=ctl=>G.group.find(g=>g.ctl===ctl);
return{
 ready(){D.scenes=KIT.scenes;D.w=KIT.pictures;S1=D.scenes.tour1;S2=D.scenes.tour2;S4=D.scenes.tour4;this.reset()},
 reset(){PR=P0();PR[0].c=2;pfLast={};pfDark=0;Object.assign(G,{scr:"main",page:1,bz:10,trayTo:0,tray:0,tab:0,ms:[],box:null,note:null,wait:0,group:[{n:ME,local:1,pr:0,ctl:1,lead:1}]})},
 // a controller takes or gives up a port
 join(ctl){if(!pfMember(ctl))G.group.push({n:"Guest "+(ctl-1),local:2,ctl,pr:pfLast[ctl]!==undefined&&PR[pfLast[ctl]]&&!G.group.some(g=>g.pr===pfLast[ctl])?pfLast[ctl]:-1})},
 quit(ctl){const g=pfMember(ctl);if(!g||ctl===1)return;if(g.pr>=0)pfLast[ctl]=g.pr;G.group=G.group.filter(m=>m!==g);if(pfHands===ctl)G.ms=[],G.box=null},
 name(ctl){const g=pfMember(ctl),p=g&&prof(g);return p?p.n:""},
 costumes:c=>CK[c],
 of(ctl){const g=pfMember(ctl),p=g&&prof(g);return p?{id:g.pr,c:p.c,k:p.k,col:p.col,tag:p.tag||""}:null},
 tags:TAGS,
 open(ctl){pfHands=ctl;G.hdrT=G.tab=0;open("profile",{g:pfMember(ctl)})},
 busy:()=>G.ms.length>0,typing:()=>G.ms.length>0&&G.scr==="keys"&&!G.box,who:()=>pfHands,fast(v){G.fast=v},press,
 tick(){if(G.page===1?G.bz<10||G.bz>38:G.bz<49||G.bz>77)G.bz=G.page===1?10:49;tick();pfDark=Math.max(0,Math.min(9,pfDark+(G.ms.length?1:-1)))},
 draw(){if(!pfDark)return;const u=pfDark/9;HSD.scene(S1);HSD.setFog(true);rects(-1,[[0,0,640,480]],[0,0,.03,.8*u]);
  const h=22*u;rects(-1,[[105,58-h+4,535,58+h-4]],[.02,.04,.1,1]);if(KIT.window(100,36,540,80,"",pfDark)&&G.ms.length){
   if(G.scr==="keys"){const k=G.kb;if(G.note)TC(G.note.s,124.5,58.5,.8,.789,{bw:391,al:1,fit:1});else header(k.say);rects(-1,[[110,116,530,160]],[.03,.03,.07,1]);TC(k.v,120,138,.7,1.15,{bw:400,al:1,fit:1});const w=Math.min(400,SIS.width(k.v,{sc:[.7,1.15]}));if(G.xA<6)rects(-1,[[322+w/2,122,324+w/2,156]],RGB.gold);const v=Math.min(1,G.tray/5);rects(-1,[[63,185+112*(1-v),577,437]],[.03,.03,.07,.94]);keyboard(k);bars([["A","Type"],["B","Delete"],["START","Done"]])}
   else drawModal();if(G.box&&G.box.kind==="ask")window2(G.box.sel)}HSD.setFog(false)}
}})();
