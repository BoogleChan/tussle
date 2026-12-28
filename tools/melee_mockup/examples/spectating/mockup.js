// Spectating a room, as proposed 2026-12-23: the select says what the players are doing; the match has a scrubber and clips.
// 640x480, y down. The select is filmed from the Native engine; the match is a real replay filmed every 4th frame.
const cv=document.getElementById('c'),c=cv.getContext('2d');c.scale(2,2);
const im=s=>{const i=new Image();i.src=s;return i};
const fontImg=im('data:image/png;base64,'+FONT_PNG),icon={};for(const k in ICONS)icon[k]=im('data:image/png;base64,'+ICONS[k]);
const FIRST=-123,LAST=GAME.last,P=GAME.players,PC=[[230,60,60],[70,110,240],[240,200,40],[60,190,80]];
const rgb=(p,a=1)=>`rgba(${p[0]},${p[1]},${p[2]},${a})`;
const GOLD=[255,204,51],VALUE=[255,214,90],LABEL=[214,214,240],WHITE=[255,255,255];
// ---- text: the game's own font, spaced as launcher.cpp's Font
const tint={};
function sheet(col){const k=col.join();if(tint[k])return tint[k];const t=document.createElement('canvas');t.width=fontImg.width;t.height=fontImg.height;const g=t.getContext('2d');g.drawImage(fontImg,0,0);g.globalCompositeOperation='source-in';g.fillStyle=rgb(col);g.fillRect(0,0,t.width,t.height);return tint[k]=t}
const width=(s,px)=>{let w=0;for(const ch of s){const g=FONT[ch];w+=(g?34.5-(g[1]+g[2]-2):13)*px/32}return w};
function raw(s,x,y,px,col,a,skew){const t=sheet(col),k=px/32;c.save();c.globalAlpha*=a;c.transform(1,0,-skew,1,skew*(y+px),0);for(const ch of s){const g=FONT[ch];if(g){c.drawImage(t,g[0]%16*32,(g[0]>>4)*32,32,32,x-(g[1]-1)*k,y,px,px);x+=(34.5-(g[1]+g[2]-2))*k}else x+=13*k}c.restore()}
function text(s,x,y,px,col=WHITE,o={}){if(o.fit)while(px>8&&width(s,px)>o.fit)px-=.5;if(o.al)x-=width(s,px)*o.al;if(o.sh!==0)raw(s,x+px*.07,y+px*.07,px,[0,0,16],.7,o.sk??.1);raw(s,x,y,px,col,o.a??1,o.sk??.1);return x+width(s,px)}
const rect=(x0,y0,x1,y1,col,a=1)=>{c.fillStyle=rgb(col,a);c.fillRect(x0,y0,x1-x0,y1-y0)};

const soft=u=>{u=Math.max(0,Math.min(1,u));return u*u*(3-2*u)};
const clock=f=>{const s=Math.max(0,Math.floor((f-FIRST)/60));return Math.floor(s/60)+':'+String(s%60).padStart(2,'0')};
// ---- state
const JOIN=1700,STEP=300;                     // the match is already this far when they come to it
let view='select',T=0,sel=0,live=JOIN,now=JOIN,pause=false,open=0,idle=1e9,say='',sayT=-1e9,clips=[],hold=0,cut=0,over=0;
const behind=()=>now<live-30;
function wakeBar(){idle=0}
function go(f){now=Math.max(FIRST,Math.min(live,f));if(!behind())now=live;wakeBar()}
function press(b){if(view!='match')return;
  if(b=='left')go(now-STEP);else if(b=='right')go(now+STEP);
  else if(b=='a'){pause=!pause;wakeBar()}
  else if(b=='b'){if(behind()||pause){now=live;pause=false}wakeBar()}
  else if(b=='down'||b=='clip'){clips.push(now);say='Saved '+clock(now);sayT=T;ding('photo')}}
let au=null;const buf={};
function ding(k){if(!au||!buf[k])return;const s=au.createBufferSource();s.buffer=buf[k];s.connect(au.destination);s.start()}
function wake(){if(au||typeof AudioContext=='undefined')return;au=new AudioContext();for(const k in SOUNDS)au.decodeAudioData(Uint8Array.from(atob(SOUNDS[k]),q=>q.charCodeAt(0)).buffer).then(b=>buf[k]=b)}
// ---- pictures
const held=new Map();let last=null;
function pic(list,i,tag){i=Math.max(0,Math.min(list.length-1,i));const k=tag+i;let g=held.get(k);if(!g){g=im('data:image/jpeg;base64,'+list[i]);held.set(k,g);if(held.size>90)held.delete(held.keys().next().value)}if(g.complete&&g.naturalWidth)last=g;return last}
function frame(x0,y0,x1,y1,l,col,a){rect(x0,y0,x1,y0+l,col,a);rect(x0,y1-l,x1,y1,col,a);rect(x0,y0+l,x0+l,y1-l,col,a);rect(x1-l,y0+l,x1,y1-l,col,a)}
// The scrubber: the clip notice's box, drawn wide under the percents.
const BX0=28,BX1=612,BY0=449,BY1=466,L0=74,L1=530,fx=f=>L0+(L1-L0)*(f-FIRST)/(live-FIRST);
function bar(){const u=soft(open/10);if(u<=0)return;const my=(BY0+BY1)/2;
  c.save();c.translate(320,my);c.scale(1,u);c.translate(-320,-my);
  rect(BX0,BY0,BX1,BY1,[5,5,10],.85);frame(BX0,BY0,BX1,BY1,1.4,[158,158,163],.75);
  text(clock(now),BX0+8,BY0+3,10.4,WHITE,{sk:0,sh:0});
  const y=my;rect(L0,y-1.5,L1,y+1.5,WHITE,.25);rect(L0,y-1.5,fx(now),y+1.5,GOLD);
  for(const p of P)for(const d of p.deaths)if(d<live){const x=fx(d);c.globalAlpha=d<=now?1:.6;c.drawImage(icon[p.ch],x-6,y-6,12,12);c.globalAlpha=1}
  for(const f of clips){const x=fx(f);rect(x-.6,BY0+2,x+.6,BY1-2,GOLD);c.fillStyle=rgb(GOLD);c.beginPath();c.moveTo(x,BY0+2);c.lineTo(x-7,BY0+5);c.lineTo(x,BY0+8);c.fill()}
  rect(fx(now)-1.5,BY0+3,fx(now)+1.5,BY1-3,WHITE);
  const s=T-sayT<90?say.replace('Saved ',''):0;
  text(s?'Saved':behind()?clock(FIRST+live-now)+' behind':pause?'Paused':'Live',BX1-8,BY0+3,10.4,s||!behind()&&!pause?VALUE:WHITE,{al:1,sk:0,sh:0});
  c.restore();
  if(u>=1){let x=0;const h=[['Left Right','5 seconds'],['A',pause?'Play':'Pause'],['B',behind()||pause?'Live':'Hold to leave'],['Down','Clip']];
    for(const[a,b]of h)x+=width(a,11)+4+width(b,11)+14;x-=14;rect(320-x/2-10,20,320+x/2+10,39,[5,5,10],.85*u);frame(320-x/2-10,20,320+x/2+10,39,1.4,[158,158,163],.75);x=320-x/2;for(const[a,b]of h){x=text(a,x,24,11,VALUE,{sk:0})+4;x=text(b,x,24,11,LABEL,{sk:0})+14}}}
function notice(){const t=T-sayT;if(t>=110||open>0)return;const u=soft(Math.min(t/10,(110-t)/10));if(u<=0)return;const x0=536,x1=616,y0=446,y1=466,mx=576,my=456;
  c.save();c.translate(mx,my);c.scale(u,u);c.translate(-mx,-my);rect(x0,y0,x1,y1,[5,5,10],.85);frame(x0,y0,x1,y1,1.4,[158,158,163],.75);text(say,mx,y0+4.5,10.4,WHITE,{al:.5,sk:0,sh:0,fit:72});c.restore()}
function draw(){
  if(view=='select'){const s=pic(SELECT,Math.floor(sel/4),'s');if(s)c.drawImage(s,0,0,640,480)}
  else{const s=pic(SHOTS,Math.round((now+125)/4)-1,'m');if(s)c.drawImage(s,0,0,640,480);bar();notice();
    if(open<=0&&behind()&&T-sayT>=110)text(clock(FIRST+live-now)+' behind',612,450,10.4,WHITE,{al:1,a:.6,sk:0,sh:0})}
  if(cut>0)rect(0,0,640,480,[0,0,0],cut<=12?cut/12:(24-cut)/12);
}
function tick(){T++;if(cut>0){cut--;if(cut==12&&view=='select')show('match',1)}
  if(view=='select'){sel++;if(sel>=SELECT.length*4-14&&!cut)cut=24;return}
  if(live<LAST)live++;else over++;
  if(!pause){const was=behind();now=was?Math.min(live,now+1):live}
  idle++;const want=pause||idle<150||hold;open=Math.max(0,Math.min(10,open+(want?1:-1)))}
function show(v,k){view=v;sel=0;if(!k)cut=0;if(v=='match'){live=now=JOIN;pause=false;open=0;idle=1e9;clips=[];sayT=-1e9}marks()}
let prev=0,acc=0;function loop(t){acc+=Math.min(100,t-(prev||t));prev=t;while(acc>=16.6){pads();tick();acc-=16.667}draw();requestAnimationFrame(loop)}
function marks(){document.getElementById('go').innerHTML=[['v','select','On the select, before a match'],['v','match','Watching the match'],['c','','Press the clip button']].map(([k,v,n])=>`<button data-k="${k}" data-v="${v}" aria-pressed="${v==view}">${n}</button>`).join('')}
marks();document.getElementById('go').onclick=e=>{const d=e.target.dataset;if(!d.k)return;wake();if(d.k=='v')show(d.v);else{if(view!='match')show('match');press('clip')}e.target.blur?.()};
const KEY={ArrowLeft:'left',ArrowRight:'right',ArrowDown:'down',a:'a',Enter:'a',s:'b',b:'b',Escape:'b',c:'clip'};
onkeydown=e=>{wake();const b=KEY[e.key.length>1?e.key:e.key.toLowerCase()];if(b){e.preventDefault();if(!e.repeat||b=='left'||b=='right')press(b)}};
const PADB=['a','','b','','','','','','','','','','','down','left','right'];let was={};
function pads(){const g=[...(navigator.getGamepads?.()||[])].find(Boolean);if(!g)return;const n={};g.buttons.forEach((b,i)=>{if(PADB[i]&&b.pressed)n[PADB[i]]=1});if(g.axes[0]<-.5)n.left=1;if(g.axes[0]>.5)n.right=1;for(const k in n){was[k]=(was[k]||0)+1;if(was[k]==1||was[k]>22&&was[k]%6==0&&(k=='left'||k=='right'))press(k)}for(const k in was)if(!n[k])delete was[k]}
let auto=true;Promise.all([fontImg,...Object.values(icon)].map(i=>i.decode())).then(()=>{if(auto)requestAnimationFrame(loop)});
// For checks: TEST('match',20,'left') shows, steps and presses without the clock.
window.TEST=async(...s)=>{auto=false;requestAnimationFrame=()=>0;for(const q of s)typeof q=='number'?Array.from({length:q},tick):q=='select'||q=='match'?show(q):press(q);draw();await new Promise(r=>setTimeout(r,80));draw()};
