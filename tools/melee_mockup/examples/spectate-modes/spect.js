// Spectating as a window over the lobby, as the user described it on 2026-12-23. The lobby is the agreed mockup (app.js) and
// goes on behind. Positions are 640x480, y down; 60 ticks a second. The window's frame, rows, portraits and letters are the
// lobby's own (Tournament mode's models); the match is a real replay filmed every 4th frame; the blue scan boot is made by hand, its
// running letters are the ones in the lobby's own background.
// What this example adds (2026-12-27): the waiting screen of an Ironman room (everyone's line) and of a Stadium contest (the event,
// whose turn it is, the standings). Everything else is examples/spectate-victory's.
"use strict";
const ov=document.getElementById("o"),q2=ov.getContext("2d");q2.scale(2,2);
const im=s=>{const i=new Image();i.src=s;return i};
const fontImg=im("data:image/png;base64,"+MED.font),icons={};for(const k in MED.icon)icons[k]=im("data:image/png;base64,"+MED.icon[k]);
const train=document.createElement("video");train.muted=true;train.loop=true;train.playsInline=true;train.src="data:video/mp4;base64,"+MED.train;
const FIRST=-123,LAST=MED.last,JOIN=1700,STEP=300;
// ---- the window. BIG: outer x0 y0 x1 y1; its screen is 4:3 inside a border of the same width all round.
const B=12,BIG=[48,17,592,431];
const S={on:false,st:"off",t:0,room:null,tune:0,load:0,need:40,live:JOIN,now:JOIN,pause:false,tl:0,tlOn:false,idle:0,mouse:null,drag:false,clips:[],say:"",sayT:0,q:0,won:"",fd:null,trOn:false,four:false,sel:0,k:0,strike:0,vic:0,base:0,win:0,teams:false,quit:false};
const settle=u=>{u=Math.max(0,Math.min(1,u));return u*u*(3-2*u)};
const outc=u=>1-(1-Math.max(0,Math.min(1,u)))**3;
const clock=f=>{const s=Math.max(0,Math.floor((f-FIRST)/60));return Math.floor(s/60)+":"+String(s%60).padStart(2,"0")};
const behind=()=>S.now<S.live-30;
// ---- text on the match: the game's own font
const tint={};function sheet(col){if(tint[col])return tint[col];const t=document.createElement("canvas");t.width=fontImg.width;t.height=fontImg.height;const g=t.getContext("2d");g.drawImage(fontImg,0,0);g.globalCompositeOperation="source-in";g.fillStyle=col;g.fillRect(0,0,t.width,t.height);return tint[col]=t}
const gw=ch=>{const g=MED.glyph[ch==="'"?",":ch];return g?34.5-(g[1]+g[2]-2):13},wide=(s,px)=>{let w=0;for(const ch of s)w+=gw(ch)*px/32;return w};
function say(s,x,y,px,col="#fff",al=0,a=1){x-=wide(s,px)*al;const t=sheet(col),k=px/32,x0=x;q2.globalAlpha*=a;for(const ch of s){const up=ch==="'",g=MED.glyph[up?",":ch];if(g)q2.drawImage(t,g[0]%16*32,(g[0]>>4)*32,32,32,x-(g[1]-1)*k,y-(up?px*.52:0),px,px);x+=gw(ch)*k}q2.globalAlpha/=a;return x}
const fill=(x0,y0,x1,y1,col)=>{q2.fillStyle=col;q2.fillRect(x0,y0,x1-x0,y1-y0)};
const LINE="rgb(158,153,168)";
const boxed=(x0,y0,x1,y1)=>{q2.beginPath();q2.roundRect(x0+.8,y0+.8,x1-x0-1.6,y1-y0-1.6,4);q2.fillStyle="rgba(5,5,10,.86)";q2.fill();q2.strokeStyle=LINE;q2.lineWidth=1.6;q2.stroke()};
// ---- the tube
const src=document.createElement("canvas");src.width=640;src.height=480;const sx=src.getContext("2d");
const hx=document.createElement("canvas");hx.width=640;hx.height=480;const hg=hx.getContext("2d",{willReadFrequently:false});   // the match as a blue scan
let runs=null;   // the background's running letters (GmTou1p, four pictures), blue
const held=new Map();let lastShot=null;
function shot(f){const i=Math.max(0,Math.min(SHOTS.length-1,Math.round((f+125)/4)-1));let g=held.get(i);if(!g){g=im("data:image/jpeg;base64,"+SHOTS[i]);held.set(i,g);if(held.size>120)held.delete(held.keys().next().value)}if(g.complete&&g.naturalWidth)lastShot=g;return lastShot}
for(let i=0;i<20;i++)shot(JOIN+i*4);
// Switching on, frames of S.tune: 0-6 dark, a blue point; 7-15 it draws out into a line; 16-27 the line parts and the scanner is
// behind it: grid, dial, running letters, a bar that scans down. That goes on until the match is loaded (never under 24 frames).
// Then S.lock: the dial closes; a bar comes down and the match is there as a blue scan; a second bar behind it brings the colour.
const T_LINE=7,T_OPEN=16,T_SNOW=28,T_LOCK=52,LOCK=44,BLUE="90,170,255";
const glow=(g,x,y,rx,a)=>{const k=g.createRadialGradient(x,y,0,x,y,rx);k.addColorStop(0,`rgba(235,248,255,${a})`);k.addColorStop(.25,`rgba(${BLUE},${.7*a})`);k.addColorStop(1,`rgba(40,90,255,0)`);g.fillStyle=k;g.fillRect(x-rx,y-rx,2*rx,2*rx)};
function bar(g,y,a,tail){const k=g.createLinearGradient(0,y-tail,0,y);k.addColorStop(0,"rgba(40,110,255,0)");k.addColorStop(1,`rgba(70,150,255,${.42*a})`);g.fillStyle=k;g.fillRect(0,y-tail,640,tail);
  const e=g.createLinearGradient(0,y-7,0,y+7);e.addColorStop(0,"rgba(70,150,255,0)");e.addColorStop(.42,`rgba(${BLUE},${.6*a})`);e.addColorStop(.5,`rgba(235,248,255,${a})`);e.addColorStop(.58,`rgba(${BLUE},${.6*a})`);e.addColorStop(1,"rgba(70,150,255,0)");g.fillStyle=e;g.fillRect(0,y-7,640,14)}
function hologram(){const s=shot(S.now);if(!s)return;   // its brightness in blue, its edges bright: the picture less itself a little aside
  hg.globalCompositeOperation="source-over";hg.globalAlpha=1;hg.drawImage(s,0,0,640,480);hg.globalCompositeOperation="difference";hg.drawImage(s,2,1.5,640,480);
  hg.globalCompositeOperation="saturation";hg.fillStyle="#808080";hg.fillRect(0,0,640,480);hg.globalCompositeOperation="lighter";hg.drawImage(hx,0,0);hg.drawImage(hx,0,0);
  hg.globalAlpha=.3;hg.globalCompositeOperation="lighter";hg.drawImage(s,0,0,640,480);hg.globalAlpha=1;hg.globalCompositeOperation="saturation";hg.fillRect(0,0,640,480);
  hg.globalCompositeOperation="multiply";hg.fillStyle="rgb(95,175,255)";hg.fillRect(0,0,640,480);hg.globalCompositeOperation="lighter";hg.fillStyle="#020a1c";hg.fillRect(0,0,640,480)}
// the scanner: t frames since the line parted; k 0..1 how far the dial has closed; a how much of it is seen
function scanner(g,t,k,a){g.save();g.globalAlpha=a;const cx=320,cy=240,up=settle(t/16);
  g.lineWidth=1;for(let i=1;i<20;i++){g.fillStyle=`rgba(${BLUE},${i%5===0?.2:.075})`;g.fillRect(i*32-.6,0,1.2,480);if(i<15)g.fillRect(0,i*32-.6,640,1.2)}
  if(runs)for(let c=0;c<2;c++)for(let i=0;i<Math.floor(26*up);i++){const y=30+i*16.4,x=c?640-34-112:34,b=.13+.34*Math.max(0,Math.sin(t*.13-i*.55+c));g.globalAlpha=a*b;g.drawImage(runs[(i+c*2)%4],x,y,112,14)}
  g.globalAlpha=a*(1-k);const z=(1.25-.25*up)*(1-.45*outc(k));
  const arc=(r,w,from,to,al)=>{g.strokeStyle=`rgba(${BLUE},${al})`;g.lineWidth=w;g.beginPath();g.arc(cx,cy,r*z,from,to);g.stroke()},P=Math.PI*2;
  arc(150,1.2,0,P,.4);arc(96,1.2,0,P,.3);for(let i=0;i<3;i++)arc(136,9,t*.035+i*P/3,t*.035+i*P/3+P*.2*up,.55);for(let i=0;i<2;i++)arc(110,4,-t*.06+i*P/2,-t*.06+i*P/2+P*.32*up,.75);
  for(let i=0;i<72;i++){const h=i*P/72,l=i%6?5:11;g.strokeStyle=`rgba(${BLUE},.55)`;g.lineWidth=1.3;g.beginPath();g.moveTo(cx+Math.cos(h)*156*z,cy+Math.sin(h)*156*z);g.lineTo(cx+Math.cos(h)*(156+l)*z,cy+Math.sin(h)*(156+l)*z);g.stroke()}
  g.fillStyle=`rgba(${BLUE},.8)`;for(const[dx,dy]of[[1,0],[-1,0],[0,1],[0,-1]])g.fillRect(cx+dx*60*z-(dx?22:1),cy+dy*60*z-(dy?22:1),dx?44:2,dy?44:2);
  g.globalAlpha=a;g.strokeStyle="rgba(150,210,255,.9)";g.lineWidth=2.5;const o=20+(1-up)*60;for(const[x,y,i,j]of[[o,o,1,1],[640-o,o,-1,1],[o,480-o,1,-1],[640-o,480-o,-1,-1]]){g.beginPath();g.moveTo(x+38*i,y);g.lineTo(x,y);g.lineTo(x,y+38*j);g.stroke()}
  g.restore()}
function tube(x0,y0,x1,y1,t,lock,off){        // off: frames since it is switched off (0 none)
  const W=x1-x0,H=y1-y0,cx=(x0+x1)/2,cy=(y0+y1)/2;q2.save();q2.beginPath();q2.roundRect(x0,y0,W,H,5);q2.clip();fill(x0,y0,x1,y1,"#02040c");
  let w=1,h=1,hot=0;const done=lock>=LOCK;
  if(off){if(off>16){q2.restore();return}const a=outc(off/9);h=Math.max(.006,1-a);w=1-settle((off-8)/8)*.995;hot=.2+.8*a}
  else if(t<T_LINE){const a=settle((t-2)/5);if(a>0)glow(q2,cx,cy,26,a);q2.restore();return}
  else if(t<T_OPEN){w=.02+.98*outc((t-T_LINE)/8);h=.006;hot=1}
  else if(t<T_SNOW){const u=(t-T_OPEN)/12;h=.006+.994*settle(u);hot=.75*(1-settle(u*1.6))}
  if(done||off){const s=shot(S.now);if(s)sx.drawImage(s,0,0,640,480)}
  else{const T=t-T_OPEN,y1_=510*settle(lock/20),y2=510*settle((lock-16)/24);
    sx.globalAlpha=1;sx.fillStyle="#020817";sx.fillRect(0,0,640,480);scanner(sx,T,settle(lock/12),1);
    if(lock>0){hologram();sx.drawImage(hx,0,0,640,Math.max(1,Math.min(480,y1_)),0,0,640,Math.max(1,Math.min(480,y1_)));
      sx.save();sx.beginPath();sx.rect(0,0,640,y1_);sx.clip();scanner(sx,T,1,.55*(1-settle((lock-12)/16)));sx.restore();
      if(y2>0){const s=shot(S.now),q=Math.max(1,Math.min(480,y2));if(s)sx.drawImage(s,0,0,s.naturalWidth,s.naturalHeight*q/480,0,0,640,q)}
      bar(sx,y1_,1,60);if(y2>0)bar(sx,y2,1,46)}
    else{const c=(T-8)%46;if(T>=8)bar(sx,c*14-20,settle(c/5),110)}
    const l=.3*(1-settle((lock-22)/20));if(l>0){sx.fillStyle=`rgba(0,4,20,${l})`;for(let y=0;y<480;y+=3)sx.fillRect(0,y,640,1.1)}}
  const hh=H*h,ww=W*w;q2.drawImage(src,cx-ww/2,cy-hh/2,ww,hh);
  if(hot>0){q2.globalCompositeOperation="lighter";q2.globalAlpha=Math.min(1,hot);const hy=Math.max(1.2,hh/2),g=q2.createLinearGradient(0,cy-hy-10,0,cy+hy+10),e=10/(2*hy+20);g.addColorStop(0,"rgba(40,100,255,0)");g.addColorStop(e,"rgba(170,220,255,.95)");g.addColorStop(1-e,"rgba(170,220,255,.95)");g.addColorStop(1,"rgba(40,100,255,0)");q2.fillStyle=g;q2.fillRect(cx-ww/2,cy-hy-10,ww,2*hy+20);q2.globalAlpha=1}
  q2.restore()}
// ---- where the window is this tick
function rect_(){const r=BIG.slice();
  if(S.st==="open")r[3]=r[1]+2*B+(r[3]-r[1]-2*B)*outc(S.t/16);
  if(S.st==="shut")r[3]=r[1]+2*B+(r[3]-r[1]-2*B)*(1-settle((S.t-S.k)/12));return r}
// ---- starting and stopping
function rooms(play){const r=L.rooms[0];L.rooms.length=Math.min(L.rooms.length,3);r.res=null;r.sim=0;r.mt=1e9;r.arm=0;r.play=play?1:0;r.p=["Ann","Bob"];r.size=2;r.q=["Dee","Jo"];Object.assign(pl("Ann"),{c:2,k:3});Object.assign(pl("Bob"),{c:12,k:1});L.rooms.forEach(o=>{o.sim=0;o.mt=1e9})}
function begin(){Object.assign(S,{on:true,st:"open",t:0,tune:0,lock:0,load:0,live:JOIN,now:JOIN,pause:false,tl:0,tlOn:false,clips:[],sayT:0,q:0,fd:null,trOn:false,sel:0,playing:!!L.rooms[0].play,black:0,off:0,won:"",vic:0,base:0})}
function shut(then){if(S.st==="shut")return;S.k=S.playing&&S.tune>T_SNOW?17:0;S.off=S.k?1:0;S.st="shut";S.t=0;S.tlOn=false;S.then=then}
function matchOn(){if(S.playing)return;S.vic=0;S.playing=true;S.tune=0;S.lock=0;S.load=0;S.live=S.now=JOIN;S.black=1;L.rooms[0].play=1}
// the match's end: the window switches off and the waiting window says who won. The little box never tells results here, only
// push notifications (the user, 2026-12-23); in training it does, as solo practice's
function matchOver(){if(!S.playing||S.st!=="on"||S.off)return;S.off=S.over=1;S.tlOn=S.pause=false}
function tickS(){WXM.t++;if(!S.on){if(S.fd&&++S.fd.t>=44)S.fd=null;return}S.t++;
  if(S.st==="open"&&S.t>=16){S.st="on";S.t=0;S.sel=0}
  if(S.playing){S.load++;if(S.st!=="shut"&&!S.off&&!(S.black&&S.black++<14)){S.tune++;if(S.tune>=T_LOCK&&S.load>=S.need||S.lock)S.lock++}
    S.live=Math.min(LAST,S.live+1);if(S.lock<=0||(!S.pause&&!behind()&&!S.drag))S.now=S.live;else if(!S.pause&&!S.drag)S.now++;if(S.live>=LAST&&S.now>=LAST-2)matchOver()}
  else if(S.st==="on"){if(S.vic){if(++S.vic>VIC){S.base=S.vic;S.vic=0;S.sel=0}}else if(++S.sel>1040)matchOn()}
  if(S.off){S.off++;if(S.over&&S.off>22){S.over=0;S.off=0;S.playing=false;S.sel=0;S.t=1;S.won=wonWords();S.vic=S.quit?0:1;S.base=0;S.black=0;L.rooms[0].play=0;}}
  if(S.st==="shut"&&S.t>=S.k+13){S.on=false;S.st="off";S.trOn=false;S.off=0;CALL.reset();if(S.then){const f=S.then;S.then=null;f()}}
  if(S.fd&&++S.fd.t){if(S.fd.t===16)S.fd.f();if(S.fd.t>=44)S.fd=null}
  const want=S.tlOn||S.pause||S.mouse&&S.lock>=LOCK;S.tl=Math.max(0,Math.min(8,S.tl+(want&&!S.off&&!S.trOn?1:-1)));
  if(S.sayT)S.sayT--;CALL.step()}
const fadeTo=f=>{if(!S.fd)S.fd={t:0,f}},black=()=>{const t=S.fd?S.fd.t:0;return!t?0:t<16?t/16:t<28?1:1-(t-28)/16};
// ---- the waiting window: rules and mode at the left, everyone's pick at the right, the line under them
const V=(from,len)=>settle((S.sel-from)/len);
const PLAYERS=[{n:"Ann",c:2,k:3,pick:170,ready:300},{n:"Bob",c:12,k:1,pick:460,ready:610},{n:"Eve",c:19,k:1,pick:250,ready:380},{n:"Hal",c:0,k:2,pick:330,ready:430}];
const PCOL=[[1,.25,.25],[.35,.65,1],[1,.8,.1],[.27,.86,.4]];
const seats_=()=>S.four?PLAYERS:PLAYERS.slice(0,2);
// ---- the match's end: the lobby room window's own result (app.js: resultAt, resultBack, victory, outSign, clank), on the waiting
// window's cards. The same frames, 14 later: the sides come together first. It stays while the players are on their results, four
// seconds at least; the page's sample is 7 seconds.
const VIC=420,VT=()=>S.vic-14;
const sides=()=>{const P=seats_();return S.four&&S.teams?[[P[0],P[2]],[P[1],P[3]]]:S.four?[[P[0],P[1]],[P[2],P[3]]]:[[P[0]],[P[1]]]};
const wins_=p=>S.four&&!S.teams?p===PLAYERS[S.win?2:0]:sides()[S.win].includes(p);
const wonWords=()=>{if(S.quit)return"Match over";const n=seats_().filter(wins_).map(p=>p.n);return n.join(" & ")+(n.length>1?" win":" wins")};
const colOf=p=>{const i=PLAYERS.indexOf(p);return S.four&&S.teams?PCOL[sides()[0].includes(p)?0:1]:PCOL[S.four?i:i?1:0]};
let SIGN=null;function sign(x,y,t,k,a,c){if(t<20)return;const f=Math.min(130,90+t),m=S4.models[12];if(!SIGN){const hd=new Set();m.forEach((j,i)=>{if(i!==13)j.d.forEach((d,k)=>hd.add(i+","+k))});SIGN={X:HSD.pose(m,{f:130}).X[13],hd}}
  clipBox(...c);HSD.setFog(false);HSD.draw(m,{f,t:[wx(x)-SIGN.X[12]*k,wy(y)-SIGN.X[13]*k,0],s:[k,k,k],hd:SIGN.hd,tint:[1,1,1,a]});HSD.setFog(true);clipBox()}
function result(x0,y0,x1,y1,a){const X0=x0+B+8,X1=x1-B-8,cx=(X0+X1)/2,PY0=y0+92,PY1=y1-B-86,t=VT(),SD=sides(),m=Math.max(SD[0].length,SD[1].length),g=6,word=m>1?150:196;
  const cw=Math.min((PY1-PY0-24)*136/188+8,((X1-X0-word)/2-g*(m-1))/m),h=(cw-8)*188/136,py=PY0+(PY1-PY0-24-h-8)/2,mid=py+(h+8)/2;
  // the inner cards' middles: touching at the clash, then out to the window's sides (resultAt's own curve)
  const touch=cw/2+1,D=(X1-X0)/2-(cw+g)*(m-1)-cw/2,d=t<0?touch+cw*.3*(t/14)**2:t<8?touch:D+(touch-D)*Math.pow(1-Math.min(1,(t-8)/20),3),sh=t>=0&&t<8?(t&1?1:-1)*4*(1-t/9):0;
  const f=Math.min(19,Math.max(0,t-14)),J=HSD.pose(S3.models[0],{f}).X[1],grow=1+(Math.max(2,Math.hypot(J[0],J[1],J[2]))-2)/4*1.4,gg=f<10?.7+.3*smooth(0,10,f):1-.3*smooth(10,19,f),gb=f<10?smooth(0,10,f):1-smooth(10,19,f),ga=t<14?0:f<10?.95*smooth(0,9,f):.95-.25*smooth(10,19,f);
  SD.forEach((L_,s)=>L_.forEach((p,i)=>{const o=s?i:L_.length-1-i,sd=s?1:-1,xm=cx+sd*(d+(cw+g)*o)+sh*sd,x=xm-cw/2,y=py,w=wins_(p),dk=w?0:smooth(20,30,t),c=colOf(p),q=1-.6*dk;
    rects(-1,[[x+1,y+1,x+cw-1,y+h+7]],[c[0]*.42*q,c[1]*.42*q,c[2]*.42*q,.92*a]);
    emblem(p.c,xm,y+h/2+4,h/105,[0,0,0,.4*a]);
    if(w&&ga>0){clipBox(x+3,y+3,x+cw-3,y+h+5);emblemFit(p.c,xm,y+h/2+4,cw*1.02,h*.8,grow,[1,gg,gb],ga*a);clipBox()}
    const pt=pict("p",p.c,p.k);if(pt>=0){clipBox(x+3,y+3,x+cw-3,y+h+5);rects(pt,[[x+4,y+4,x+cw-4,y+h+4]],[1-.62*dk,1-.62*dk,1-.6*dk,a],{rgb:1});clipBox()}
    nineT(S4.models[12][15].d[0].tex[0].im,x,y,x+cw,y+h+8,5,.6,[Math.min(1,c[0]+.12)*q,Math.min(1,c[1]+.12)*q,Math.min(1,c[2]+.12)*q,a]);
    if(!w)sign(xm,y+h*.72,t,cw*.0095,a,[x+3,y+3,x+cw-3,y+h+5]);
    TC(p.n,x,y+h+22,.54,.58,{bw:cw,al:1,fit:1,col:[(c[0]*.6+.4)*q,(c[1]*.6+.4)*q,(c[2]*.6+.4)*q,a]})}));
  if(t>=0&&t<12)clankAt(cx,mid,t,a,cw/42);
  if(t>=14){const v=word*.98/285,z=11*v,k=(106-z)/106,e=v*k;HSD.setFog(false);HSD.draw(S3.models[0],{f,t:[wx(cx)*k,wy(mid)*k-2.5*e,0],s:[e,e,v],tint:[1,1,1,a]});HSD.setFog(true)}}
// clank with the cards' size (a room's portrait is 42 across)
function clankAt(x,y,f,a,k){const t=pict("k",0,f>>1);if(t<0)return;const s=(3+f*.1333)*CU*k,r=-f*.1309,C=Math.cos(r)*s,S_=Math.sin(r)*s,q=(u,v)=>[wx(x+u*C-v*S_),wy(y+u*S_+v*C),0,(u+1)/2,(v+1)/2],A=q(-1,-1),Z=q(1,-1),E=q(1,1),F=q(-1,1);HSD.quads(t,[...A,...Z,...E,...A,...E,...F],[1,1,1,CA*a],{rgb:1})}
function status(){const w=seats_().filter(p=>S.sel<p.ready);if(w.length>1)return"Waiting for "+w.length+" players";if(w.length)return"Waiting for "+w[0].n;return S.sel<940?"Picking the stage, "+[9,7,5,3][Math.max(0,Math.min(3,Math.floor((S.sel-620)/75)))]+" left":"The match is starting"}
// ---- the select's own Ready bar (mncharsel.c, mu_ready_draw): the band as measured there from READY TO FIGHT, that banner's own
// letters, in from both sides over 10 frames, then the flash of PRESS START. Its measure: a door 201 across, the band at y 86-140.
const rdImg=im("data:image/png;base64,"+MED.ready),rdGold=()=>{const c=document.createElement("canvas");c.width=165;c.height=12;const g=c.getContext("2d");g.drawImage(rdImg,0,0);g.globalCompositeOperation="source-in";g.fillStyle="rgb(255,177,50)";g.fillRect(0,0,165,12);return c};let rdWord=null;
const rdBand=(()=>{const K=4,W=201*K,H=62*K,c=document.createElement("canvas");c.width=W;c.height=H;const g=c.getContext("2d"),d=g.createImageData(W,H);
  for(let j=0;j<H;j++)for(let i=0;i<W;i++){const X=((i+.5)/K-4)/96.5-1,Y=((j+.5)/K-2)*192/54,u=Math.abs(X);if(u>=1)continue;const t=1+31*u**3,b=127+15*u**3,red=v=>Math.max(159,Math.min(252,159+(v-b)*2.6));let R=255,A=0;
    if(Y<t-5.3)continue;if(Y<t)A=249*(1-(t-Y)/5.3);else if(Y<t+14)A=249-126*(Y-t)/14;else if(Y<b){R=0;A=174}else if(Y<b+13)A=red(Y);else{const T=b+13,r=Math.min(1,Math.max(0,(Y-T)/(188-T))),half=.597+(.485-.597)*r;A=red(Y)*Math.max(0,Math.min(1,1-(u-half)/.0155))*(Y>188?Math.max(0,1-(Y-188)/5.3):1);if(u>=.597)A=Math.max(A,red(Y)*Math.max(0,1-(Y-T)/5.3))}
    const f=Math.min(1,(1-u)/.16);d.data.set([R,0,0,A*f*f*(3-2*f)],(j*W+i)*4)}g.putImageData(d,0,0);return c})();
function ready(x,yc,w,f,a,cl,cr){const k=w/201,swing=(img,from,ox,X0,Y0,X1,Y1,al)=>{const r=f>=10?0:from*(1-f/10)*Math.PI/180,c=Math.cos(r),s=Math.sin(r);if(c<=0)return;const n=f>=10?1:24;q2.globalAlpha=a*al;
    for(let i=0;i<n;i++){const at=e=>{const X=X0+(X1-X0)*e,dx=X-ox,q=300/(300-(-dx*s+104*c-104));return[100+(ox+dx*c+104*s-100)*q,q]},[A,p]=at(i/n),[Z,q]=at((i+1)/n),m=(p+q)/2,lo=Math.min(A,Z),hi=Math.max(A,Z);q2.drawImage(img,img.width*i/n,0,img.width/n,img.height,x+lo*k,yc+(Y0-113)*m*k,(hi-lo)*k+(n>1?.3:0),(Y1-Y0)*m*k)}};
  if(!rdWord&&rdImg.naturalWidth)rdWord=rdGold();q2.save();q2.beginPath();q2.rect(cl,yc-60,cr-cl,120);q2.clip();
  swing(rdBand,-242,100.5,0,84,201,146,1);const g=f<=10?10:10+(f-10)%90,K=[[10,0],[33,.297],[55,0],[78,.297],[100,0]];let v=0;for(let i=0;i<4;i++)if(g<=K[i+1][0]){v=K[i][1]+(K[i+1][1]-K[i][1])*(g-K[i][0])/(K[i+1][0]-K[i][0]);break}
  if(rdWord)swing(rdWord,237,103,33,91.5,182.7,121.5,1-v);q2.restore()}
function waiting(x0,y0,x1,y1,a){if(WXM.k)return modeWait(x0,y0,x1,y1,a);const T=S.vic||S.sel+S.base,VT_=(from,len)=>settle((T-from)/len);
  const X0=x0+B+8,X1=x1-B-8;
  const ot=a;a*=VT_(0,8);
  const ra=S.vic?1-settle((S.vic-VIC+12)/12):0,W_=S.vic?ra*settle((VT()-14)/10):0,wt=S.vic?settle((S.vic-VIC+10)/10):S.base?1:1;   // the title: who won, then the wait's
  if(S.vic&&W_>0)TC(S.won,X0+140,y0+31,.68,.72,{bw:X1-X0-280,al:1,fit:1,col:[1,.8,.3,a*W_]});else if(!S.vic)TC("WAITING FOR MATCH",X0,y0+31,.68,.72,{bw:X1-X0,al:1,col:[1,1,1,a*(S.base?V(0,10):1)]});
  TC("Room 1",X0,y0+31,.46,.5,{col:[.8,.8,.84,a]});if(S.won&&!S.vic)TC(S.won,X1-110,y0+31,.46,.5,{bw:110,al:2,fit:1,col:[1,.8,.3,a*(S.base?V(0,10):1)]});else TC("Game 1",X1-110,y0+31,.46,.5,{bw:110,al:2,col:[.8,.8,.84,a*(S.vic?ra:1)]});
  // the room's main rules in one line: the lobby's own room row
  {const u=outc((T-2)/14);if(u>0){const all=S.sel>=seats_().reduce((m,p)=>Math.max(m,p.ready),0),st=S.vic?"Strike":!all?"Striking":S.sel<940?"Striking":"Battlefield";
    const x=X0-(1-u)*560-(1-ot)*600,w=X1-X0,y=y0+64;clipBox(x0+B,y0+B,x1-B,y1-B);plate(x,y,w,.95,false,[104,w-44]);TM("Melee",x+20,y,.56,.6,{bw:80,fit:1});
    const L_=["Stock 4","8:00","Best of 3",st],W=L_.map(v=>SIS.width(v,{sc:[.5,.56]})),sum=W.reduce((p,v)=>p+v,0),room=w-44-104-24,gap=(room-sum)/L_.length;let q=x+116+gap/2;L_.forEach((v,i)=>{TM(v,q,y,.5,.56);q+=W[i]+gap});clipBox()}}
  // the ports, or the match's end
  if(S.vic)result(x0,y0,x1,y1,a*ra*settle(S.vic/8));
  const P=S.vic?[]:seats_(),n=P.length,gap=n>2?9:34,PY0=y0+92,PY1=y1-B-86,cw=Math.min((PY1-PY0-24)*136/188+8,(X1-X0-gap*(n-1))/n),h=(cw-8)*188/136,left=(X0+X1-cw*n-gap*(n-1))/2,py=PY0+(PY1-PY0-24-h-8)/2;
  P.forEach((p,i)=>{const u=outc((S.sel-10-i*4)/14);if(u<=0)return;const x=left+i*(cw+gap),y=py+(1-u)*14,c=PCOL[n>2?i:i?1:0],got=S.sel>=p.pick;
    rects(-1,[[x+1,y+1,x+cw-1,y+h+7]],[c[0]*.42,c[1]*.42,c[2]*.42,.92*a*u]);
    if(got){const d=S.sel-p.pick,t=pict("p",p.c,p.k),e=outc(d/10),dx=(1-e)*30;emblem(p.c,x+cw/2,y+h/2+4,h/105,[0,0,0,.4*a]);if(t>=0){clipBox(x+3,y+3,x+cw-3,y+h+5);rects(t,[[x+4+dx,y+4,x+cw-4+dx,y+h+4]],[1,1,1,a*e],{rgb:1});clipBox();if(d<14)rects(-1,[[x+3,y+3,x+cw-3,y+h+5]],[1,1,1,.55*(1-d/14)*a])}}
    else{const z=.5+.5*Math.sin(S.sel/14+i);TC("?",x,y+h/2-4,1.5*cw/132,1.6*cw/132,{bw:cw,al:1,col:[c[0],c[1],c[2],(.35+.45*z)*a*u]})}
    nineT(S4.models[12][15].d[0].tex[0].im,x,y,x+cw,y+h+8,5,.6,[Math.min(1,c[0]+.12),Math.min(1,c[1]+.12),Math.min(1,c[2]+.12),a*u]);
    if(S.sel>=p.ready)ready(x+2,y+h*.7,cw-4,S.sel-p.ready,a,x,x+cw);
    TC(p.n,x,y+h+22,.54,.58,{bw:cw,al:1,fit:1,col:[c[0]*.6+.4,c[1]*.6+.4,c[2]*.6+.4,a*u]})});
  // what is going on, and the line
  const by=y1-B-72,u=VT_(20,12)*a;
  rects(-1,[[X0,by,X1,by+30]],[.05,.05,.1,.85*u]);rects(-1,[[X0,by,X1,by+1.2],[X0,by+28.8,X1,by+30]],[.6,.6,.64,.7*u]);
  const s=S.vic?"The players are on the results":status(),d="...".slice(0,S.sel>=940?3:1+Math.floor(S.sel/22)%3);const wd=SIS.width(s+"...",{sc:[.58,.6]});TC(s+d,(X0+X1-wd)/2,by+15,.58,.6,{col:[1,1,1,u]});
  TC("In line",X0,by+49,.44,.48,{col:[.8,.8,.84,u]});const Q=["Dee","Jo"].concat(S.q?[ME]:[]);let qx=X0+66;Q.forEach((m,i)=>{const p=pl(m);if(p&&u>0){stock(p.c,p.k,qx,by+49,20,u);qx+=24;const c=m===ME?RGB.gold:RGB.w;TC(m,qx,by+49,.44,.48,{col:[c[0],c[1],c[2],u]});qx+=SIS.width(m,{sc:[.44,.48]})+18}});
  TC("2 watching",X1-130,by+49,.44,.48,{bw:130,al:2,col:[.68,.68,.7,u]})}
// ---- Ironman and Stadium
// The room's row (its mode and rules), what everyone is doing, and the line, are the waiting screen's own; only its middle differs.
const WXM={k:"",hide:0,st:0,t:0};
const WX_LINES=[[2,21,9,0,19,12,7,14,20,3],[12,18,2,24,10,16,8,22,5,13],[19,0,15,9,11,4,2,17,1,23],[0,9,20,2,16,6,21,14,3,18]];   // the order pack.py's pictures have
const WX_AT=[3,1,2,4],WX_OUT=[0,0,1,0];
function rulesRow(x,y,w,name,cells){plate(x,y,w,.95,false,[104,w-44]);TM(name,x+20,y,.56,.6,{bw:80,fit:1});const room=w-44-104-24,full=cells.reduce((p,v)=>p+SIS.width(v,{sc:[.5,.56]}),0),sx=.5*Math.min(1,(room-10*cells.length)/full),W=cells.map(v=>SIS.width(v,{sc:[sx,.56]})),gap=(room-W.reduce((p,v)=>p+v,0))/cells.length;let q=x+116+gap/2;cells.forEach((v,i)=>{TM(v,q,y,sx,.56);q+=W[i]+gap})}
function wxFace(p,c,k,x,y,cw,a,col,dark){const h=(cw-8)*188/136,q=1-.6*dark;rects(-1,[[x+1,y+1,x+cw-1,y+h+7]],[col[0]*.42*q,col[1]*.42*q,col[2]*.42*q,.92*a]);emblem(c,x+cw/2,y+h/2+4,h/105,[0,0,0,.4*a]);const t=pict("p",c,k);if(t>=0)rects(t,[[x+4,y+4,x+cw-4,y+h+4]],[1-.62*dark,1-.62*dark,1-.6*dark,a],{rgb:1});nineT(S4.models[12][15].d[0].tex[0].im,x,y,x+cw,y+h+8,5,.6,[Math.min(1,col[0]+.12)*q,Math.min(1,col[1]+.12)*q,Math.min(1,col[2]+.12)*q,a]);return h+8}
function ironView(x0,y0,x1,y1,a){const X0=x0+B+8,X1=x1-B-8,P=seats_(),n=P.length,PY0=y0+86,PY1=y1-B-80,H=(PY1-PY0)/n,rh=Math.min(H-6,96),cw=Math.min(72,(rh-8)*136/188+8),side=H<70;   // side: three or four rows, the name and the count left of the icons
  P.forEach((p,i)=>{const u=outc((WXM.t-10-i*4)/14);if(u<=0)return;const c=PCOL[n>2?i:i?1:0],y=PY0+H*i+(H-rh)/2+(1-u)*14,al=a*u,line=WX_LINES[i],at=WX_AT[i],out=n>2&&WX_OUT[i],cur=line[at],ink=c.map(v=>v*.6+.4);
    const h=wxFace(p,cur,0,X0,y+(rh-((cw-8)*188/136+8))/2,cw,al,c,out?1:0),tx=X0+cw+12,ix=side?tx+92:tx;
    TC(p.n,tx,side?y+rh/2-9:y+15,.54,.58,{bw:side?84:150,fit:1,col:[...ink.map(v=>v*(out?.5:1)),al]});
    TC(out?"Out":at+1+" of "+line.length,side?tx:X1-120,side?y+rh/2+11:y+15,side?.42:.46,side?.46:.5,{bw:116,al:side?0:2,col:[.8,.8,.84,al*(out?.7:1)]});
    // the line, left to right: gone by dark, the one whose turn it is in the box, the rest as they come
    const room=X1-ix-6,s=Math.min(30,room/line.length-6),st=(room-s)/(line.length-1),yc=y+rh*(side?.5:.66);
    line.forEach((f,k)=>{const x=ix+k*st,gone=k<at||out,hid=WXM.hide&&k>at&&!out;
      if(k===at&&!out){rects(-1,[[x-4,yc-s/2-4,x+s+4,yc+s/2+4]],[c[0]*.42,c[1]*.42,c[2]*.42,.92*al]);const z=.55+.45*Math.sin(WXM.t/14);nineT(S4.models[12][15].d[0].tex[0].im,x-5,yc-s/2-5,x+s+5,yc+s/2+5,4,.6,[Math.min(1,c[0]+.12+.3*z),Math.min(1,c[1]+.12+.3*z),Math.min(1,c[2]+.12+.3*z),al])}
      if(hid)TC("?",x-2,yc,.62,.68,{bw:s+4,al:1,col:[.62,.62,.66,al]});else{const t=pict("s",f,0);if(t>=0)rects(t,[[x,yc-s/2,x+s,yc+s/2]],gone?[.3,.3,.32,al]:[1,1,1,al],{rgb:1})}})})}
// Stadium: the event and whose turn it is on top, the standings under them on the contest's own rows
const WX_SHOW=[{ev:"Home-Run Contest",turn:1,got:["1187.4 ft","",""],sub:"3 of 5"},{ev:"Break the Targets",turn:2,got:["0:24.61","0:27.08",""],sub:"4 of 5"},{ev:"Tennis",turn:-1,got:["","",""],sub:"5 of 5"},{ev:"",turn:-2,got:["","",""],sub:"4 of 5"}];
const WX_PTS=[5,3,2,4];
function cupView(x0,y0,x1,y1,a){const X0=x0+B+8,X1=x1-B-8,cx=(X0+X1)/2,P=seats_(),n=P.length,E=WX_SHOW[WXM.st],PY0=y0+88,u0=outc((WXM.t-6)/14)*a;
  TC(E.ev||"Voting on the next event",X0,PY0+14,.86,.92,{bw:X1-X0,al:1,fit:1,col:[1,1,1,u0]});
  TC("Event "+E.sub,X0,PY0+40,.48,.52,{bw:X1-X0,al:1,col:[.8,.8,.84,u0]});
  const order=P.map((_,i)=>i).sort((a,b)=>WX_PTS[b]-WX_PTS[a]||a-b),top=PY0+56,room=y1-B-80-top,H=Math.min(50,room/n);
  order.forEach((i,k)=>{const p=P[i],u=outc((WXM.t-12-k*4)/14);if(u<=0)return;const y=top+(room-H*n)/2+H*(k+.5),c=PCOL[n>2?i:i?1:0],al=a*u,x=X0+(1-u)*40,on=E.turn===i,w=X1-X0,ink=[...c.map(v=>v*.6+.4),al];
    plate(x,y,w,1.05,on);TC(String(1+WX_PTS.slice(0,n).filter(v=>v>WX_PTS[i]).length),x+12,y,.7,.76,{bw:26,al:1,col:[1,1,1,al]});stock(p.c,p.k,x+50,y,28,al);
    TC(p.n,x+88,y,.6,.64,{bw:120,fit:1,col:ink});
    const said=E.got[i]||(on?"Playing now":E.turn===-1?"Playing now":"");if(said)TC(said,x+212,y,.54,.58,{bw:150,al:1,fit:1,col:E.got[i]?[1,1,1,al]:[1,.8,.3,al*(.6+.4*Math.sin(WXM.t/14))]});
    TC(WX_PTS[i]+(WX_PTS[i]===1?" point":" points"),x+w-150,y,.6,.64,{bw:116,al:2,col:[1,1,1,al]})})}
function waitLine(x0,y0,x1,y1,a,words){const X0=x0+B+8,X1=x1-B-8,by=y1-B-72;rects(-1,[[X0,by,X1,by+30]],[.05,.05,.1,.85*a]);rects(-1,[[X0,by,X1,by+1.2],[X0,by+28.8,X1,by+30]],[.6,.6,.64,.7*a]);const w=SIS.width(words+"...",{sc:[.58,.6]});TC(words+"...".slice(0,1+(WXM.t/22|0)%3),(X0+X1-w)/2,by+15,.58,.6,{col:[1,1,1,a]});
  TC("In line",X0,by+49,.44,.48,{col:[.8,.8,.84,a]});const Q=["Dee","Jo"].concat(S.q?[ME]:[]);let qx=X0+66;Q.forEach(m=>{const p=pl(m);if(!p)return;stock(p.c,p.k,qx,by+49,20,a);qx+=24;const c=m===ME?RGB.gold:RGB.w;TC(m,qx,by+49,.44,.48,{col:[c[0],c[1],c[2],a]});qx+=SIS.width(m,{sc:[.44,.48]})+18});TC("2 watching",X1-130,by+49,.44,.48,{bw:130,al:2,col:[.68,.68,.7,a]})}
function modeWait(x0,y0,x1,y1,a){const X0=x0+B+8,X1=x1-B-8,al=a*settle(WXM.t/8),iron=WXM.k==="iron";
  TC(iron?"WAITING FOR MATCH":"STADIUM CONTEST",X0,y0+31,.68,.72,{bw:X1-X0,al:1,col:[1,1,1,al]});TC("Room 1",X0,y0+31,.46,.5,{col:[.8,.8,.84,al]});if(iron)TC("Ann wins",X1-110,y0+31,.46,.5,{bw:110,al:2,col:[1,.8,.3,al]});
  const u=outc((WXM.t-2)/14);if(u>0){clipBox(x0+B,y0+B,x1-B,y1-B);rulesRow(X0-(1-u)*560,y0+64,X1-X0,iron?"Ironman":"Stadium",iron?["Winner advances","10 fighters","Stock 4","8:00"]:["5 events","Best of 2 tries","Vote"]);clipBox()}
  if(iron)ironView(x0,y0,x1,y1,al);else cupView(x0,y0,x1,y1,al);
  const E=WX_SHOW[WXM.st],P=seats_();waitLine(x0,y0,x1,y1,al*settle((WXM.t-20)/12),iron?"Waiting for Bob":E.turn>=0?P[Math.min(E.turn,P.length-1)].n+"'s turn":E.turn===-1?"Everyone is playing":"The players are voting")}
// ---- the hints under the window, in the lobby's own teal bars
function hints(a,age){const n=a.length,o={sc:[.4,.5]},N=a.map(([b,s])=>SIS.width(b,o)+SIS.width(s,o)+30),X0=48,W=544-5*(n-1),sum=N.reduce((p,v)=>p+v,0),k=Math.min(1,W/sum),q=k<1?0:Math.min((W-sum)/n,60),t=S4.models[6][1].d[0].tex[0].im,e=1-settle(age);let x0=X0+(W-sum*k-q*n)/2;rects(-1,[[44,431,596,459]],[.01,.01,.03,.9*settle(age)]);
  a.forEach(([b,s],i)=>{const w=N[i]*k+q,x=x0+(i<n/2?-1:1)*e*600;x0+=w+5;rects(-1,[[x+3,437,x+w-3,455]],[.02,.05,.08,.92]);nineT(t,x,436,x+w,456,8,.875,[.2,.7,.9,1]);const c=.4*Math.min(1,k),A=SIS.width(b,{sc:[c,.5]}),Z=SIS.width(s,{sc:[c,.5]}),X=x+(w-A-15-Z)/2;TC(b,X,446.45,c,.5);rects(-1,[[X+A+4.5,445.1,X+A+10.5,446.9]],RGB.w);TC(s,X+A+15,446.45,c,.5)})}
const hintList=()=>{const z=["Z","Train"],q=["Y",S.q?"Leave line":"Join line"];if(!S.playing)return[q,z,["B","Close"]];if(S.tlOn)return[["Left Right","Move"],["A",S.pause?"Play":"Pause"],["D-pad down","Clip"],["B",behind()||S.pause?"Live":"Back"]];return[["X","Timeline"],q,z,["B","Close"]]};
// ---- the timeline over the match, at the bottom of its screen
const TX0=106,TX1=472,TY0=392,TY1=411,fx=f=>TX0+(TX1-TX0)*(f-FIRST)/(S.live-FIRST),fAt=x=>FIRST+(S.live-FIRST)*Math.max(0,Math.min(1,(x-TX0)/(TX1-TX0)));
function timeline(){const u=settle(S.tl/8);if(u<=0)return;const dy=(1-u)*34,y=(TY0+TY1)/2;q2.save();q2.beginPath();q2.rect(60,29,520,390);q2.clip();q2.translate(0,dy);
  boxed(68,TY0,572,TY1);say(clock(S.now),76,TY0+4.6,10.8);
  fill(TX0,y-1.7,TX1,y+1.7,"rgba(255,255,255,.25)");fill(TX0,y-1.7,fx(S.now),y+1.7,"#ffcc33");
  for(const p of MED.P)for(const d of p.deaths)if(d<S.live){q2.globalAlpha=d<=S.now?1:.6;q2.drawImage(icons[p.ch],fx(d)-7,y-7,14,14);q2.globalAlpha=1}
  for(const f of S.clips){const x=fx(f);fill(x-.6,TY0+2,x+.6,TY1-2,"#ffcc33");q2.fillStyle="#ffcc33";q2.beginPath();q2.moveTo(x,TY0+2);q2.lineTo(x-7,TY0+5.5);q2.lineTo(x,TY0+9);q2.fill()}
  fill(fx(S.now)-1.6,TY0+3,fx(S.now)+1.6,TY1-3,"#fff");
  say(behind()?clock(FIRST+S.live-S.now)+" behind":S.pause?"Paused":"Live",564,TY0+4.6,10.8,behind()?"#fff":"#ffd65a",1);
  const m=S.mouse;if(m&&m[1]>TY0-8&&m[1]<TY1+8&&m[0]>=TX0&&m[0]<=TX1&&!S.drag){const f=fAt(m[0]),s=shot(f),x=Math.max(68,Math.min(572-108,m[0]-54));boxed(x,TY0-92,x+108,TY0-4);if(s)q2.drawImage(s,x+4,TY0-88,100,75);say(clock(f),x+54,TY0-14.5,9.5,"#fff",.5)}
  q2.restore()}
// ---- solo practice's window and notices, not a second kind: box, noteIn, words and the rest are its agreed mockup's code
// (mockups/room-solo/room.js), which the game draws with Menu::window_draw; CALL is its logic (lobby_practice.cpp, Caller): the
// same places, frames, words, countdown and Hold. Over the big window there is no small picture, so the box comes in as the notice
// alone, as it does over practice started from the lobby.
function tie(o,src,w,h){if(o.t===undefined){o.t=HSD.addTex(1,1,new Uint8Array([0,0,0,255]));o.t=HSD.tex.length-1}gl.bindTexture(gl.TEXTURE_2D,HSD.tex[o.t].t);gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,src);
 for(const[p,q]of[[gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE],[gl.TEXTURE_MIN_FILTER,gl.LINEAR],[gl.TEXTURE_MAG_FILTER,gl.LINEAR]])gl.texParameteri(gl.TEXTURE_2D,p,q);return o.t}
const LOOK={w:152,a:.75};
const BOXR=618,BOXT=20,TAB=17;
function poly(pts,col){const a=[],P=q=>[wx(q[0]),wy(q[1]),0,0,0];for(let i=1;i<pts.length-1;i++)a.push(...P(pts[0]),...P(pts[i]),...P(pts[i+1]));HSD.quads(-1,a,col,{})}
const edges=(x0,y0,x1,y1,l,c)=>rects(-1,[[x0,y0,x1,y0+l],[x0,y1-l,x1,y1],[x0,y0+l,x0+l,y1-l],[x1-l,y0+l,x1,y1-l]],c);
const LAB={};
function words(s){if(LAB[s])return LAB[s];const S=4,c=document.createElement("canvas"),x=c.getContext("2d");c.height=20*S;const F=`900 ${13.2*S}px "Arial Black","BIZ UDPGothic",sans-serif`;x.font=F;x.textBaseline="alphabetic";const w=x.measureText(s).width;c.width=Math.ceil(w)+8;x.font=F;x.fillStyle="#000";x.fillText(s,4,14.8*S);const o={w:c.width/S*.72};tie(o,c);return LAB[s]=o}
function tabWords(s,a,x0,x1,yc){if(!s||a<=0)return;const o=words(s),w=Math.min(x1-x0,o.w);rects(o.t,[[x1-w,yc-9,x1,yc+9]],[1,1,1,a],{rgb:1})}
// the box: slide 0 to 1, the label (old and new, lt), pic(B, alpha) draws the match or null, n the notice it has turned into, c how far (0 to 1)
function box(slide,old,lab,lt,pic,n,c){const W=LOOK.w,H=W*.75,A=LOOK.a,dx=(1-slide)*(W+16+660-BOXR),x1=BOXR+dx,y1=BOXT+H+TAB+13,x0=x1-W-16,y0=y1-H-TAB-13,g=[.62,.62,.64,A];
 edges(x0,y0,x1,y1,2.5,g);
 const px0=x0+8,px1=x1-8,py1=y1-7.5,py0=py1-H,B=[px0,py0,px1,py1];
 poly([[px0+9,py0-TAB],[px1+1.5,py0-TAB],[px1+1.5,py0-1.5],[px0-1.5,py0-1.5]],g);edges(px0-1.5,py0-1.5,px1+1.5,py1+1.5,1.5,[.52,.52,.54,A]);
 if(pic&&c<1)pic(B,A);if(n&&c>0){rects(-1,[B],[.02,.02,.04,(pic?.85:.85)*c]);noteIn(n,B,Math.max(0,2*c-1))}
 const s=lt/12,yc=py0-1-TAB/2,X0=px0+11,X1=px1-1;if(lt<12)tabWords(old,Math.max(0,1-2*s),X0,X1,yc);tabWords(lab,lt<12?Math.max(0,2*s-1):1,X0,X1,yc)}
// what the notice says, in the picture's place: a face and two lines, the countdown, and the buttons to hold
function noteIn(n,B,a){if(a<=0)return;const[x0,y0,x1,y1]=B,w=x1-x0,mid=(x0+x1)/2,L=(n.say.includes("\n")?n.say:halves(n.say)).split("\n"),big=n.cnt!==undefined,count=big&&!n.free,f=n.c>=0?34:0;
 const tx=x0+6+f,tw=w-12-f,ty=count?y0+19:big?y0+34:y0+46,k0={sc:[.46,.54]},sx=.46*Math.min(1,...L.map(t=>tw/SIS.width(t,k0)));
 if(f)face({c:n.c,k:n.k||0},x0+22,ty+8,.42,false);
 L.forEach((t,i)=>TC(t,tx,ty+i*18,sx,.54,{bw:tw,al:1,col:[1,1,1,a]}));
 if(count){const s=Math.max(0,Math.ceil(n.cnt/60)),k=n.cnt%60,p=n.cnt>0&&k>50?1+.18*(k-50)/10:1,q=s<=3?[1,.45,.35]:RGB.gold;TC(String(s),mid-30,y0+67,1*p,1.1*p,{bw:60,al:1,col:[q[0],q[1],q[2],a]})}
 if(big){const bx=x0+7,bw=w-14,y=y1-13,fl=Math.min(1,CALL.hold/45);nineT(S4.models[6][1].d[0].tex[0].im,bx,y-9,bx+bw,y+9,7,.875,[.2,.7,.9,a]);if(fl>0)rects(-1,[[bx+4,y-6,bx+4+(bw-8)*fl,y+6]],[1,.8,.25,.55]);
  const HZ="Hold Z",GO=n.go||"Go now",kk={sc:[.38,.46]},c0=Math.min(1,(bw-34)/(SIS.width(HZ,kk)+SIS.width(GO,kk))),o={sc:[.38*c0,.46]},A=SIS.width(HZ,o),C=SIS.width(GO,o),q=bx+(bw-A-C-18)/2,col=[1,1,1,a];TC(HZ,q,y+.3,.38*c0,.46,{col});rects(-1,[[q+A+5.5,y-.9,q+A+12.5,y+.9]],col);TC(GO,q+A+18,y+.3,.38*c0,.46,{col})}}
const halves=t=>{const w=t.split(" ");let b=1,d=1e9;for(let i=1;i<w.length;i++){const q=Math.abs(w.slice(0,i).join(" ").length-w.slice(i).join(" ").length);if(q<d){d=q;b=i}}return w.slice(0,b).join(" ")+"\n"+w.slice(b).join(" ")};
const soft=u=>u<=0?0:u>=1?1:u*u*(3-2*u);
const CALL={now:null,next:null,in:0,note:0,label:"",old:"",turn:12,shown:null,hold:0,rel:false,over:0,
  reset(){Object.assign(this,{now:null,next:null,in:0,note:0,label:"",old:"",turn:12,shown:null,hold:0,rel:false,over:0})},
  tell(n){n.open=0;if(n.calls||n.offers)n.count=600;else n.news=230;const w=this.now;if(!w){this.now=n;return}
    if(!w.closing){if(w.kind==="turn")return;if(w.kind==="invite"&&n.kind==="over"){this.next=n;return}if(w.kind==="invite"&&n.kind!=="turn")return}
    w.closing=true;if(!this.next||this.next.kind==="line"||n.kind==="turn")this.next=n},
  lab(s){if(s===this.label)return;this.old=this.label;this.label=s;this.turn=this.in>0?0:12},
  asks(){const n=this.now;return n&&!n.closing&&(n.calls||n.offers)},
  step(){const live=S.trOn&&S.playing&&S.lock>=LOCK,ended=S.trOn&&!S.playing&&S.won;this.over=ended?this.over+1:0;
    if(this.over===70)this.tell({kind:"over",offers:1,title:"Room 1",say:S.q?"Match over.\nYou're 3rd.":"The match\nis over.",c:-1,go:"Go back",then:toWindow});
    if(this.now&&this.now.kind==="over"&&live)this.now.closing=true;
    const n=this.now;if(!zHeld)this.rel=true;
    if(!n)this.hold=0;else if(n.closing){this.hold=0;if(--n.open<=0){this.now=this.next;this.next=null}}else if(n.open<9)n.open++;
    else if(!n.calls&&!n.offers){if(--n.news<=0)n.closing=true}
    else{if(n.count>0)n.count--;this.hold=zHeld&&this.rel?this.hold+1:Math.max(0,this.hold-3);
      if(this.hold>=45||n.count<=0){if(n.offers&&this.hold<45)n.closing=true;else{this.hold=0;n.closing=true;this.rel=false;n.then()}}}
    const picture=live||ended&&this.over<80,up=this.now&&!this.now.closing,want=up||this.now&&this.next||picture;
    if(up){this.shown=this.now;this.lab(ended?S.won:this.now.title)}else if(picture)this.lab(ended?S.won:"Ann vs Bob");
    if(this.in===0)this.note=up?10:0;else if(up)this.note=Math.min(10,this.note+1);else if(want)this.note=Math.max(0,this.note-1);
    if(this.turn<12)this.turn++;this.in=Math.max(0,Math.min(18,this.in+(want?1:-1)))},
  draw(){if(!this.in)return;const n=this.shown,live=S.trOn&&(S.playing&&S.lock>=LOCK||this.over);
    box(soft((this.in-8)/10),this.old,this.label,this.turn,live&&smallPic,n&&{say:n.say,c:n.c,k:n.k,cnt:n.calls||n.offers?n.count:undefined,free:n.offers,go:n.go},live?this.note/10:n?1:0)}};
let zHeld=false;const SMALL={};function smallPic(Q,A){const g=shot(S.now);if(g&&g!==SMALL.s){tie(SMALL,g);SMALL.s=g}if(SMALL.t!==undefined)rects(SMALL.t,[Q],[1,1,1,A],{rgb:1})}
function training(){fadeTo(()=>{CALL.reset();S.trOn=true;S.tlOn=S.pause=false;S.now=S.live;if(S.playing&&S.lock<LOCK){S.tune=T_LOCK;S.lock=LOCK}train.currentTime=0;train.play().catch(()=>{})})}
// back from practice: the match has to be caught up with again, and the window's boot covers that
function toWindow(){fadeTo(()=>{CALL.reset();S.trOn=false;train.pause();S.st="on";S.t=1;S.tune=0;S.lock=0;S.load=0;S.black=0;S.now=S.live})}
const SI={};function stockImg(c,k){const id=c+"_"+k;if(id in SI)return SI[id];const q=PB&&PI["s"+id];if(!q)return null;const[,,,w,h,n,o]=q,v=document.createElement("canvas");v.width=w;v.height=h;const g=v.getContext("2d"),d=g.createImageData(w,h);for(let i=0;i<w*h;i++){const p=o+PB[o+n*4+i]*4;d.data.set(PB.subarray(p,p+4),i*4)}g.putImageData(d,0,0);return SI[id]=v}
// ---- one picture
const lobbyDraw=draw,lobbyPress=press,lobbyTick=tick;
draw=function(){
  lobbyDraw();q2.clearRect(0,0,640,480);if(!S.on){over_();return}
  const r=rect_(),[x0,y0,x1,y1]=r,open=S.st==="open"?S.t/16:S.st==="shut"?1-Math.max(0,S.t-S.k)/12:1;
  rects(-1,[[0,0,640,480]],[0,0,.02,.72*settle(open)]);
  if(S.trOn){if(train.readyState>1)q2.drawImage(train,0,0,640,480);else fill(0,0,640,480,"#123");over_();return}
  rects(-1,[[x0+B-1,y0+B-1,x1-B+1,y1-B+1]],[.012,.014,.035,.985]);frame_(x0,y0,x1,y1);hints(hintList(),open);
  const sx0=x0+B,sy0=y0+B,sx1=x1-B,sy1=y1-B;
  if(S.playing||S.black){const bl=S.black&&S.black<14;
    if(bl)waiting(x0,y0,x1,y1,1-settle(S.black/7));
    if(sy1-sy0>4&&!bl){ if(S.st==="open"||S.st==="shut"&&S.t>=S.k){q2.save();q2.beginPath();q2.rect(sx0,sy0,sx1-sx0,sy1-sy0);q2.clip();fill(sx0,sy0,sx1,sy1,"#02040c");q2.restore();if(S.st==="open"&&S.tune>3){q2.save();q2.beginPath();q2.rect(sx0,sy0,sx1-sx0,sy1-sy0);q2.clip();tube(BIG[0]+B,BIG[1]+B,BIG[2]-B,BIG[3]-B,S.tune,S.lock,0);q2.restore()}}
      else tube(sx0,sy0,sx1,sy1,S.tune,S.lock,S.off)}
    if(S.st==="on"&&S.lock>=LOCK&&!S.off){timeline();
      if(S.sayT>0)saved();
      if(S.tl===0&&!S.sayT&&behind())say(clock(FIRST+S.live-S.now)+" behind",570,398,10.8,"#fff",1,.75)}}
  else if(S.st==="on")waiting(x0,y0,x1,y1,1);
  over_();
};
// what lies over everything: the 2D picture goes down into the lobby's, then the box (and the fade) over it
const FLAT={};function over_(){const b=black();if(!CALL.in&&!b)return;tie(FLAT,ov);HSD.scene(S1);HSD.setFog(false);rects(FLAT.t,[[0,0,640,480]],[1,1,1,1],{rgb:1});q2.clearRect(0,0,640,480);CALL.draw();if(b>0)rects(-1,[[-1,-1,641,481]],[0,0,0,b])}
// the clip buttons' notice as the game has it (gx_osd.cpp, show_notice): 80 by 20, out of its middle in 10 frames, 90, and back
function saved(){const o=Math.max(0,Math.min(1,Math.min((110-S.sayT)/10,S.sayT/10))),u=settle(o),dy=S.tl>0?-74:-41,cx=532,cy=450+dy;q2.save();q2.translate(cx,cy);q2.scale(u,u);
  const e=(a,b,c,d,l,k)=>{q2.fillStyle=k;q2.fillRect(a,b,c-a,l);q2.fillRect(a,d-l,c-a,l);q2.fillRect(a,b+l,l,d-b-2*l);q2.fillRect(c-l,b+l,l,d-b-2*l)};
  fill(-36,-6.4,36,6.6,"rgba(5,5,10,.86)");e(-40,-10,40,10,1.4,"rgba(158,158,163,.75)");e(-37,-7.4,37,7.6,1,"rgba(133,133,138,.75)");say(S.say,0,-5.3,10.4,"#fff",.5);q2.restore()}
// the frame: a piece of the lobby's own big frame, the same width on all four sides: its grey body, and its light rounded line (the
// lobby's picture of it, 49) round the outside and round the screen
function frame_(x0,y0,x1,y1){const R=10,b=[45/255,40/255,49/255,1],q=[[x0,y0+R,x0+B,y1-R],[x1-B,y0+R,x1,y1-R]];
  for(let i=0;i<R*2;i++){const y=i/2,k=R-y-.25,d=R-Math.sqrt(R*R-k*k);q.push([x0+d,y0+y,x1-d,y0+y+.5],[x0+d,y1-y-.5,x1-d,y1-y])}
  q.push([x0+B,y0+R,x1-B,y0+B],[x0+B,y1-B,x1-B,y1-R]);rects(-1,q,b);
  const l=[LN[0],LN[1],LN[2],1];nineT(49,x0-.6,y0-.6,x1+.6,y1+.6,12,1,l);if(y1-y0>2*B+10)nineT(49,x0+B-2.4,y0+B-2.4,x1-B+2.4,y1-B+2.4,Math.min(9,(y1-y0-2*B)/2),1,l)}
const LN=[.62,.6,.66];
// ---- input
tick=function(){lobbyTick();tickS()};
const goF=f=>{S.now=Math.max(FIRST,Math.min(S.live,f));if(!behind())S.now=S.live};
function clip_(){if(S.lock<LOCK||S.off)return;S.clips.push(S.now);S.say="Saved "+clock(S.now);S.sayT=110;ding("photo")}
press=function(b,ch){
  if(!S.on){if(b==="y"&&G.scr==="lobby"&&G.focus==="rooms"&&!G.box&&!G.ms.length&&settled()){G.room===0?begin():note("This page only has Room 1's match.");return}if(b==="z"||b==="clip")return;return lobbyPress(b,ch)}
  if(S.st!=="on"||S.off)return;
  if(S.fd)return;
  if(S.trOn){if(b==="b")toWindow();return}
  if(b==="z"){if(!CALL.asks())training();return}   // while a notice asks for the practice buttons, they answer it
  if(b==="y"&&!S.tlOn){S.q^=1;const r=L.rooms[0];r.q=["Dee","Jo"].concat(S.q?[ME]:[]);if(S.q)CALL.tell({kind:"line",title:"Room 1",say:"You're 3rd\nin line.",c:-1});else CALL.tell({kind:"line",title:"Room 1",say:"You left\nthe line.",c:-1});return}
  if(b==="clip"||b==="dd"){clip_();return}
  if(S.playing&&S.lock>=LOCK){
    if(b==="x"){S.tlOn=!S.tlOn;if(!S.tlOn){S.pause=false}return}
    if(S.tlOn||S.tl>0){if(b==="left")return goF(S.now-STEP);if(b==="right")return goF(S.now+STEP);if(b==="a"){S.pause=!S.pause;return}
      if(b==="b"&&(S.tlOn||S.pause||behind())){if(behind()||S.pause){S.now=S.live;S.pause=false}else S.tlOn=false;return}}
    if(b==="b"&&behind()){S.now=S.live;return}}
  if(b==="b")shut()};
let au=null;const sbuf={};function ding(k){if(!au||!sbuf[k])return;const s=au.createBufferSource();s.buffer=sbuf[k];s.connect(au.destination);s.start()}
function wake(){if(au||typeof AudioContext==="undefined")return;au=new AudioContext();for(const k in SOUNDS)au.decodeAudioData(Uint8Array.from(atob(SOUNDS[k]),q=>q.charCodeAt(0)).buffer).then(b=>sbuf[k]=b)}
const pos=e=>{const r=ov.getBoundingClientRect();return[(e.clientX-r.left)*640/r.width,(e.clientY-r.top)*480/r.height]},inside=p=>p[0]>60&&p[0]<580&&p[1]>29&&p[1]<419;
const usable=()=>S.on&&S.st==="on"&&S.playing&&S.lock>=LOCK&&!S.off&&!S.trOn&&!S.fd;
ov.onpointermove=e=>{const p=pos(e);S.mouse=usable()&&inside(p)?p:null;if(S.drag)goF(fAt(p[0]))};ov.onpointerleave=()=>{if(!S.drag)S.mouse=null};
ov.onpointerdown=e=>{wake();const p=pos(e);if(usable()&&p[1]>TY0-8&&p[1]<TY1+8&&p[0]>68&&p[0]<572){if(p[0]>TX1+6){S.now=S.live;S.pause=false;return}S.drag=true;ov.setPointerCapture(e.pointerId);goF(fAt(p[0]))}};ov.onpointerup=()=>S.drag=false;
const KEYS={ArrowUp:"up",ArrowDown:"down",ArrowLeft:"left",ArrowRight:"right",Enter:"a",Escape:"b",Backspace:"b",x:"x",y:"y",z:"z",c:"clip",s:"start"};
onkeydown=e=>{if(e.ctrlKey||e.metaKey||e.altKey||e.target.tagName==="BUTTON"&&e.key==="Enter")return;wake();const b=KEYS[e.key.length===1?e.key.toLowerCase():e.key];if(b){e.preventDefault();if(b==="z")zHeld=true;if(!e.repeat||/left|right|up|down/.test(b))press(b)}};
onkeyup=e=>{if(e.key.toLowerCase()==="z")zHeld=false};onblur=()=>zHeld=false;
let padZ=false;const was={};function pads(){const p=[...(navigator.getGamepads?.()||[])].find(Boolean);if(!p)return;const o=i=>p.buttons[i]?.pressed,x=p.axes[0]||0,y=p.axes[1]||0,s={a:o(0),b:o(1),x:o(2),y:o(3),z:o(5)||o(7),start:o(9),up:y<-.5||o(12),down:y>.5,dd:o(13),left:x<-.5||o(14),right:x>.5||o(15)};
  if(s.z!==padZ)zHeld=padZ=!!s.z;
  for(const k in s){was[k]=s[k]?(was[k]||0)+1:0;if(was[k]===1||was[k]>18&&was[k]%5===0&&/left|right|up|down/.test(k))press(k==="dd"&&!S.on?"down":k)}}
// ---- the page's buttons
const GO=[["on","Lobby: a match is on"],["wait","Lobby: nobody is playing yet"]],EV=[["y","Y: spectate"],["over","The match ends"],["note","Send a notice"],["turn","Your turn comes"],["slow","Slow connection"],["four","4 players"],["teams","Teams"],["win","The other side wins"],["quit","Ended early"]],WX_BTNS=[["iron","Ironman room"],["hide","Lines hidden"],["cup","Stadium contest"],["next","Stadium: next moment"],["none","An ordinary room"]];
const TG={slow:()=>S.need>40,four:()=>S.four,teams:()=>S.teams,win:()=>S.win,quit:()=>S.quit};
const btns=()=>{document.getElementById("go").innerHTML=GO.map(([k,n])=>`<button data-k="${k}" aria-pressed="${S.start===k}">${n}</button>`).join("");document.getElementById("ev").innerHTML=EV.map(([k,n])=>`<button data-k="${k}"${k in TG?` aria-pressed="${!!TG[k]()}"`:""}>${n}</button>`).join("");document.getElementById("md").innerHTML=WX_BTNS.map(([k,n])=>`<button data-k="${k}" aria-pressed="${k==="hide"?!!WXM.hide:k===(WXM.k||"none")}">${n}</button>`).join("")};
function toLobby(play){S.on=false;S.st="off";S.playing=false;S.start=play?"on":"wait";S.fd=null;CALL.reset();G.host=true;crew(true);enter();rooms(play);G.bz=49;G.focus="rooms";G.room=0;G.inv=0;btns()}
function wxMode(k){if(k==="hide")WXM.hide^=1;else if(k==="next"){WXM.k="cup";WXM.st=(WXM.st+1)%WX_SHOW.length;WXM.t=0}else{WXM.k=k==="none"?"":k;WXM.t=0}if(k==="hide")WXM.k="iron";if(!S.on||S.playing){toLobby(false);press("y")}WXM.t=0;btns()}
function act(k){if(WX_BTNS.some(m=>m[0]===k))return wxMode(k);if(k==="on"||k==="wait")toLobby(k==="on");else if(k==="y"){if(!S.on){G.focus="rooms";G.room=0}press("y")}else if(k==="over")S.trOn||S.playing?matchOver():matchOn();
  else if(k==="note"){const p=pl("Kim");if(S.on)CALL.tell({kind:"invite",offers:1,title:"Group invite",say:"Kim\ninvites you",c:p.c,k:p.k,go:"Leave room",then:()=>fadeTo(()=>{toLobby(true);S.fd={t:16}})})}
  else if(k==="turn"){const p=pl("Ann");if(S.on&&S.st==="on")CALL.tell({kind:"turn",calls:1,title:"Room 1",say:"Your match\nwith Ann",c:p.c,k:p.k,go:"Go now",then:()=>fadeTo(()=>{toLobby(true);S.fd={t:16}})})}
  else if(k==="slow"){S.need=S.need>40?40:260;btns()}else if(k==="four"){S.four=!S.four;if(!S.four)S.teams=false;btns()}else if(k==="teams"){S.teams=!S.teams;if(S.teams)S.four=true;btns()}else if(k==="win"){S.win^=1;btns()}else if(k==="quit"){S.quit=!S.quit;btns()}}
onclick=e=>{const k=e.target.dataset&&e.target.dataset.k;if(k){wake();act(k);e.target.blur()}};
(async()=>{try{
  const z=Uint8Array.from(atob(PACK),c=>c.charCodeAt(0)),b=new Uint8Array(await new Response(new Blob([z]).stream().pipeThrough(new DecompressionStream("deflate"))).arrayBuffer());
  const n=new DataView(b.buffer).getUint32(0,true),base=4+n;window.D=JSON.parse(new TextDecoder().decode(b.subarray(4,base)));
  window.gl=document.getElementById("c").getContext("webgl",{alpha:false,antialias:true,preserveDrawingBuffer:true});if(!gl)throw Error("WebGL is off in this browser, and the mockup draws with it.");HSD.init(gl);
  for(const[w,h,k,o]of D.tex){let p;if(k===4)p=b.slice(base+o,base+o+w*h*4);else{p=new Uint8Array(w*h*4);for(let i=0;i<w*h;i++)p.fill(b[base+o+i],i*4,i*4+4)}HSD.addTex(w,h,p)}
  FONT=D.font.tex;SIS.init({g:D.font.g,tex:HSD.tex[FONT]});S1=D.scenes[1];S2=D.scenes[2];S3=D.scenes[3];S4=D.scenes[4];await loadPics();
  runs=[23,24,25,26].map(i=>{const[w,h,k,o]=D.tex[i],c=document.createElement("canvas");c.width=w;c.height=h;const d=new ImageData(w,h);for(let j=0;j<w*h;j++){const v=k===4?b[base+o+j*4+3]:b[base+o+j];d.data.set([130,200,255,v],j*4)}c.getContext("2d").putImageData(d,0,0);return c});await Promise.all([fontImg,...Object.values(icons)].map(i=>i.complete?0:new Promise(r=>i.onload=i.onerror=r)));
  toLobby(true);let last=performance.now(),acc=0;const F=1000/60;
  const loop=t=>{if(window.HOLD)return;acc=Math.min(acc+t-last,100);last=t;let k=0;while(acc>=F-.5){acc-=F;pads();tick();k=1}if(k)draw();requestAnimationFrame(loop)};window.isReady=true;requestAnimationFrame(loop);
}catch(e){document.getElementById("err").textContent=e.stack||String(e)}})();
// For checks: await TEST("on",60,"y",20) goes to a start, steps, presses, and draws
window.TEST=async(...s)=>{while(!window.isReady)await new Promise(r=>setTimeout(r,50));window.HOLD=1;for(const q of s)typeof q==="number"?Array.from({length:q},tick):q.startsWith("!")?act(q.slice(1)):q==="on"||q==="wait"?toLobby(q==="on"):press(q);draw();await new Promise(r=>setTimeout(r,90));draw();return JSON.stringify([S.st,S.t,S.tune,S.lock,S.tl,S.off,S.sel])};
// a sheet of frames in one picture: SHEET(columns, scale, [steps, steps, ...])
window.SHEET=async(cols,steps)=>{const W=1280/cols|0,H=W*.75|0,c=document.createElement("canvas"),g=c.getContext("2d");c.width=1280;c.height=H*Math.ceil(steps.length/cols);for(let i=0;i<steps.length;i++){await TEST(...steps[i]);for(const id of["c","o"])g.drawImage(document.getElementById(id),i%cols*W,(i/cols|0)*H,W,H)}let v=document.getElementById("sheet");if(!v){v=document.createElement("img");v.id="sheet";v.style.cssText="position:fixed;left:0;top:0;width:100vw;z-index:9";document.body.append(v)}v.src=c.toDataURL();await v.decode();return c.height};
