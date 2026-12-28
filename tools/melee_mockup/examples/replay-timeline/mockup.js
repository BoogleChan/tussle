// The replay page's Timeline tab, as proposed 2026-12-21. 640x480, y down, as the launcher draws it.
const cv=document.getElementById('c'),c=cv.getContext('2d');c.scale(2,2);
const im=s=>{const i=new Image();i.src=s;return i};
const page=im('data:image/png;base64,'+PAGE_PNG),fontImg=im('data:image/png;base64,'+FONT_PNG);
const icon={};for(const k in ICONS)icon[k]=im('data:image/png;base64,'+ICONS[k]);
const FIRST=-123,LAST=GAME.last,NAME={2:'Fox',12:'Peach'};
const PC=[[230,60,60],[70,110,240],[240,200,40],[60,190,80]];
const rgb=(p,a=1)=>`rgba(${p[0]},${p[1]},${p[2]},${a})`,mix=(p,q,k)=>p.map((v,i)=>Math.round(v+(q[i]-v)*k));
const GOLD=[255,204,51],VALUE=[255,214,90],LABEL=[214,214,240],WHITE=[255,255,255],DIM=[140,140,170];
const P=GAME.players,byPort={};P.forEach((p,i)=>{p.i=i;byPort[p.port]=p});
const MOVE={1:'item',2:'jab',3:'jab',4:'jab',5:'rapid jab',6:'dash attack',7:'forward tilt',8:'up tilt',9:'down tilt',10:'forward smash',11:'up smash',12:'down smash',13:'neutral air',14:'forward air',15:'back air',16:'up air',17:'down air',18:'neutral B',19:'side B',20:'up B',21:'down B',50:'getup attack',51:'getup attack',52:'pummel',53:'forward throw',54:'back throw',55:'up throw',56:'down throw',61:'ledge attack',62:'ledge attack'};
// ---- text: the game's own font, spaced as launcher.cpp's Font
const tint={};
function sheet(col){const k=col.join();if(tint[k])return tint[k];const t=document.createElement('canvas');t.width=fontImg.width;t.height=fontImg.height;const g=t.getContext('2d');g.drawImage(fontImg,0,0);g.globalCompositeOperation='source-in';g.fillStyle=rgb(col);g.fillRect(0,0,t.width,t.height);return tint[k]=t}
const width=(s,px)=>{let w=0;for(const ch of s){const g=FONT[ch];w+=(g?34.5-(g[1]+g[2]-2):13)*px/32}return w};
function raw(s,x,y,px,col,a,skew){const t=sheet(col),k=px/32;c.save();c.globalAlpha*=a;c.transform(1,0,-skew,1,skew*(y+px),0);for(const ch of s){const g=FONT[ch];if(g){c.drawImage(t,g[0]%16*32,(g[0]>>4)*32,32,32,x-(g[1]-1)*k,y,px,px);x+=(34.5-(g[1]+g[2]-2))*k}else x+=13*k}c.restore()}
function text(s,x,y,px,col=WHITE,o={}){if(o.fit)while(px>8&&width(s,px)>o.fit)px-=.5;if(o.al)x-=width(s,px)*o.al;if(o.sh!==0)raw(s,x+px*.07,y+px*.07,px,[0,0,16],.7,o.sk??.1);raw(s,x,y,px,col,o.a??1,o.sk??.1);return x+width(s,px)}
const rect=(x0,y0,x1,y1,col,a=1)=>{c.fillStyle=rgb(col,a);c.fillRect(x0,y0,x1-x0,y1-y0)};
const rr=(x0,y0,x1,y1,r)=>{c.beginPath();c.roundRect(x0,y0,x1-x0,y1-y0,r)};
// ---- what the replay says
const conv=GAME.conv;
const at=(arr,f)=>{let lo=0,hi=arr.length-1;while(lo<hi){const m=(lo+hi+1)>>1;arr[m][0]<=f?lo=m:hi=m-1}return arr[lo]};
function kind(a){                       // what an action is, for the close view
  if(a<=13)return'gone';if(a>=44&&a<=69||a==212||a==214)return'attack';if(a>=70&&a<=74)return'lag';if(a>=75&&a<=91||a==38)return'hit';if(a>=341)return'special';
  if(a>=178&&a<=182)return'shield';if(a>=183&&a<=204)return a>=199&&a<=204?'dodge':'hit';if(a>=205&&a<=211)return'hit';if(a>=213&&a<=222)return'grab';if(a>=223&&a<=232)return'hit';
  if(a>=233&&a<=236)return'dodge';if(a>=239&&a<=244)return'hit';if(a>=252&&a<=263)return'ledge';if(a>=322&&a<=323)return'gone';return''}
const KCOL={special:[250,190,70],attack:[255,120,60],lag:[150,90,60],hit:[235,60,150],shield:[70,170,255],grab:[190,110,255],dodge:[90,230,210],ledge:[240,220,120],gone:[60,60,70]};
const KNAME={special:'using a special',attack:'attacking',lag:'landing lag',hit:'being hit',shield:'shielding',grab:'grabbing',dodge:'dodging',ledge:'on the ledge',gone:'out'};
// Moments: kills, combos of 3 hits or 20%, a stock lost without a combo.
const moments=[];
for(const k of conv)if(k.kill||k.m.length>=3||k.p1-k.p0>=20)moments.push({s:k.s,e:k.e,a:k.a,d:k.d,k});
for(const p of P)for(const d of p.deaths)if(!conv.some(k=>k.kill&&k.d==p.port&&Math.abs(k.e-d)<30))moments.push({s:d-90,e:d,a:-1,d:p.port,sd:1});
// The clip button's marks: what you see is the 8 seconds before the press.
const CLIP=480,START=m=>m.clip?m.s:m.s-30;
function addClip(f){moments.push({s:Math.max(FIRST,f-CLIP),e:f,clip:1,a:-1,d:-1});moments.sort((a,b)=>START(a)-START(b))}
addClip(2345);
const clock=f=>{f=Math.max(0,f-FIRST);const s=Math.floor(f/60);return Math.floor(s/60)+':'+String(s%60).padStart(2,'0')};
// ---- state
let now=moments[0].s-30,play=false,acc=0,speed=1,zoom=0,view0=FIRST,view1=LAST,want0=FIRST,want1=LAST;
let sel=null,view='time',box=null,sound='photo',cut=null,win=null,msg='',msgT=-1e9,T=0,fade=null;
const SPAN=[LAST-FIRST,1200,240],SPD=[.125,.25,.5,1,2,4];
const note=s=>{msg=s;msgT=T};
const inside=m=>now>=START(m)&&now<=m.e,cur=()=>sel&&inside(sel)?sel:moments.filter(m=>!m.clip&&inside(m)).pop()||moments.filter(inside).pop();
function aim(){if(!zoom){want0=FIRST;want1=LAST;return}const s=SPAN[zoom];want0=Math.max(FIRST,Math.min(LAST-s,now-s/2));want1=want0+s}
function go(f){now=Math.max(FIRST,Math.min(LAST,f));if(cut){const e=cut.end?'e':'s';cut[e]=now;if(cut.s>cut.e){[cut.s,cut.e]=[cut.e,cut.s];cut.end^=1}}aim()}
function press(b){
  if(view!='time'){if(b=='clip'||b=='down')clip();else if(b=='b')show('time');return}
  if(fade){if(b=='b'||b=='a')fade=null;return}
  if(win){const n=win.rows.length;
    if(b=='up'||b=='down')win.i=(win.i+(b=='up'?n-1:1))%n;
    else if((b=='left'||b=='right')&&win.i==0)win.you^=1;
    else if((b=='left'||b=='right')&&win.i==1)win.other^=1;
    else if(b=='b')win=null;
    else if(b=='a'){if(win.i==0){win.you^=1;return}if(win.i==1){win.other^=1;return}
      const len=cut.e-cut.s;
      if(win.i==4){note('Saved '+clock(FIRST+len)+' as a clip');win=cut=null}
      else if(len>3600)note('The Lab records a minute at most');
      else if(win.i==3){note('Saved to the Lab\u2019s recordings'.replace('\u2019',''));win=cut=null}
      else fade={t:T,you:P[win.you],he:P[win.you^1],other:win.other,f:cut.s}}
    return}
  const step=zoom==2?10:zoom==1?30:60;
  if(b=='left')go(now-step);else if(b=='right')go(now+step);
  else if(b=='fl'){play=false;go(now-1)}else if(b=='fr'){play=false;go(now+1)}
  else if(b=='slow'||b=='fast'){speed=SPD[Math.max(0,Math.min(5,SPD.indexOf(speed)+(b=='fast'?1:-1)))]}
  else if(b=='z'){zoom=(zoom+1)%3;aim()}
  else if(b=='l'||b=='r'){if(cut){cut.end=b=='r'?1:0;now=cut.end?cut.e:cut.s;aim()}else note('The other tabs stay as they are')}
  else if(b=='down'){const m=moments.find(m=>START(m)>now+1);if(m&&!cut){go(START(m));sel=m}}
  else if(b=='up'){const m=moments.filter(m=>START(m)<now-(play?45:1)).pop();if(m&&!cut){go(START(m));sel=m}}
  else if(b=='x'){if(cut)return;const m=cur();play=false;cut=m&&m.clip?{s:m.s,e:m.e,end:0}:m?{s:Math.max(FIRST,m.s-60),e:Math.min(LAST,m.e+60),end:0}:{s:now,e:Math.min(LAST,now+300),end:1};now=cut.end?cut.e:cut.s;aim()}
  else if(b=='b'){if(cut)cut=null;else if(zoom){zoom=0;aim()}else note('B goes back to the list')}
  else if(b=='a'){if(cut){win={i:2,you:cur()&&cur().a>=0?byPort[cur().a].i:0,other:0,t:T,rows:['You play','Opponent','Practice in Training CE','Save to the Lab','Save as a clip']};return}
    play=!play;if(play&&now>=LAST)now=FIRST}
}
// ---- drawing
const X0=52,X1=606,fx=f=>X0+(X1-X0)*(f-view0)/(view1-view0);
const hold=new Map();let lastShot=null;
function shot(f){let i=Math.max(0,Math.min(SHOTS.length-1,Math.round((f+125)/4)-1)),g=hold.get(i);if(!g){g=im('data:image/jpeg;base64,'+SHOTS[i]);hold.set(i,g);if(hold.size>90)hold.delete(hold.keys().next().value)}if(g.complete&&g.naturalWidth)lastShot=g;return lastShot}
function lane(p,y){
  const col=PC[p.port],h=13,close=view1-view0<700;
  rect(X0,y,X1,y+h,[255,255,255],.05);const last=X1-13;c.drawImage(icon[p.ch],28,y-1.5,16,16);
  c.save();c.beginPath();c.rect(X0,y-3,X1-X0+4,h+6);c.clip();
  if(close){for(let i=0;i<p.act.length;i++){const a=p.act[i],e=(p.act[i+1]||[LAST])[0];if(e<view0||a[0]>view1)continue;const k=kind(a[1]);if(k)rect(fx(a[0]),y+1,Math.max(fx(a[0])+.7,fx(e)-.5),y+h-1,KCOL[k],.85)}}
  else for(const k of conv)if(k.a==p.port){const x0=fx(k.s),x1=Math.max(x0+2.5,fx(k.e));if(x1<X0||x0>X1)continue;
    const big=k.kill||k.m.length>=3||k.p1-k.p0>=20;rect(x0,big?y+1:y+4,x1,big?y+h-1:y+h-4,k.kill?mix(col,WHITE,.25):col,big?1:.55);
    if(big||view1-view0<2000)for(const m of k.m)rect(fx(m[0])-.4,y+3,fx(m[0])+.6,y+h-3,WHITE,.75);
    if(k.kill&&x1<=X1+1){const d=byPort[k.d],q=Math.min(last+3,x1);c.drawImage(icon[d.ch],q-6,y-1.5,16,16);c.strokeStyle='rgb(255,40,40)';c.lineWidth=1.6;c.beginPath();c.moveTo(q-4,y+1);c.lineTo(q+8,y+12);c.moveTo(q+8,y+1);c.lineTo(q-4,y+12);c.stroke()}}
  c.restore()}
function graph(y0,y1){rect(X0,y0,X1,y1,[20,20,60],.86);
  const span=view1-view0,every=span>3000?1200:span>500?300:60;c.save();c.beginPath();c.rect(X0,y0,X1-X0,y1-y0);c.clip();
  for(let f=Math.ceil(view0/every)*every;f<view1;f+=every)rect(fx(f)-.25,y0,fx(f)+.5,y1,WHITE,.14);
  for(const p of P){c.strokeStyle=rgb(PC[p.port]);c.lineWidth=1.6;c.beginPath();const n=280;for(let i=0;i<=n;i++){const f=view0+span*i/n,v=p.pct[Math.max(0,Math.min(p.pct.length-1,Math.floor((f-FIRST)/4)))],x=X0+(X1-X0)*i/n,y=y1-2-Math.min(1,v/140)*(y1-y0-5);i?c.lineTo(x,y):c.moveTo(x,y)}c.stroke()}
  c.restore()}
function hints(list,y){let x=30;for(const[b,s]of list){x=text(b,x,y,10.5,VALUE,{sk:0})+4;x=text(s,x,y,10.5,LABEL,{sk:0})+11}}
// ---- the clip notice in a match: the spectate window's box (lobby_screen.cpp window_draw), with letters as small as Slippi's
// "Delay: 2f" (its place worked out from mu_slippi_splash.c and IfAll's camera: right end 612, y 445 to 455, letters 10.4)
const IN=10,HOLD=90,soft=u=>u*u*(3-2*u),live=im('data:image/jpeg;base64,'+ONLINE);let au=null;const buf={};
function ding(k){if(!au)return;const s=au.createBufferSource();s.buffer=buf[k];s.connect(au.destination);s.start()}
function wake(){if(au||typeof AudioContext=='undefined')return;au=new AudioContext();for(const k in SOUNDS)au.decodeAudioData(Uint8Array.from(atob(SOUNDS[k]),q=>q.charCodeAt(0)).buffer).then(b=>buf[k]=b)}
function clip(){const f=view=='p4'?now:597;box={t:box&&box.t<IN+HOLD+IN?Math.min(box.t,IN):0,say:'Saved '+clock(f)};if(view=='p4')addClip(now);if(buf[sound])ding(sound)}
function show(v){view=v;box=null;win=cut=fade=null;play=false;if(v=='p4'){now=1700;play=true;speed=1}aim();marks()}
function frame(x0,y0,x1,y1,l,col,a){rect(x0,y0,x1,y0+l,col,a);rect(x0,y1-l,x1,y1,col,a);rect(x0,y0+l,x0+l,y1-l,col,a);rect(x1-l,y0+l,x1,y1-l,col,a)}
function notice(bottom){if(!box||box.t>=2*IN+HOLD)return;const u=soft(Math.min(1,box.t/IN,(2*IN+HOLD-box.t)/IN)),W=72,H=13,x1=616,x0=x1-W-8,y1=bottom,y0=y1-H-7,g=[158,158,163],mx=(x0+x1)/2,my=(y0+y1)/2;if(u<=0)return;
  c.save();c.translate(mx,my);c.scale(u,u);c.translate(-mx,-my);   // it opens from its middle, and closes into it
  const bx0=x0+4,bx1=x1-4,by1=y1-3.5,by0=by1-H;frame(x0,y0,x1,y1,1.4,g,.75);
  frame(bx0-1,by0-1,bx1+1,by1+1,1,[133,133,138],.75);rect(bx0,by0,bx1,by1,[5,5,10],.85);
  text(box.say,(bx0+bx1)/2,by0+1.2,10.4,WHITE,{al:.5,sk:0,sh:0,fit:W-4});c.restore()}
function drawMatch(){if(view=='net'){c.drawImage(live,0,0,640,480);text('Delay: 2f',612.6,444.7,10.4,WHITE,{al:1,a:.5,sk:0,sh:0});notice(460)}
  else{const s=shot(now);if(s)c.drawImage(s,0,0,640,480);notice(460)}}
function draw(){
  if(view!='time'){drawMatch();return}
  c.drawImage(page,0,0,640,480);const s=shot(now);if(s)c.drawImage(s,162,64,316,237);
  c.strokeStyle='rgb(14,210,65)';c.lineWidth=4;rr(160,62,480,303,6);c.stroke();
  if(T-msgT<240){rect(330,33,612,53,[8,50,22],1);text(msg,608,36,13,VALUE,{al:1,fit:270})}
  rect(27,337,613,471,[7,6,20]);c.strokeStyle='rgba(170,175,190,.8)';c.lineWidth=1.2;c.save();c.beginPath();c.rect(20,440,600,32);c.clip();rr(24.5,316,615.5,466,8);c.stroke();c.restore();
  // L and R's tabs keep their row; the lanes and the percents under it
  const m=cur(),la=P[0],lb=P[1];lane(la,340);graph(357,385);lane(lb,389);
  if(zoom){rect(X0,406,X1,409,WHITE,.12);const g=f=>X0+(X1-X0)*(f-FIRST)/(LAST-FIRST);rect(g(view0),405.5,g(view1),409.5,LABEL,.9);for(const q of moments)if(q.k&&q.k.kill)rect(g(q.e)-.5,405,g(q.e)+1,410,[255,60,60])}
  c.save();c.beginPath();c.rect(X0-3,336,X1-X0+6,76);c.clip();
  for(const q of moments)if(q.clip){const x=fx(q.e),on=q==m&&!cut;if(on)rect(fx(q.s),357,x,385,GOLD,.16);rect(x-.6,357,x+.6,385,GOLD);c.fillStyle=rgb(GOLD);c.beginPath();c.moveTo(x,357);c.lineTo(x-9,361);c.lineTo(x,365);c.fill()}
  if(m&&!cut&&!m.clip){c.strokeStyle=rgb(GOLD,.55+.3*Math.sin(T/12));c.lineWidth=1.4;const y=m.a==lb.port||m.a<0&&m.d==lb.port?388:339;rr(fx(m.s)-2,y,Math.max(fx(m.s)+4,fx(m.e)+2),y+15,3);c.stroke()}
  if(cut){const a=fx(cut.s),b=fx(cut.e);rect(X0,338,a,404,[0,0,0],.55);rect(b,338,X1,404,[0,0,0],.55);rect(a,338,b,404,GOLD,.14);
    for(const[x,on]of[[a,!cut.end],[b,cut.end]]){rect(x-1,337,x+1,405,on?GOLD:LABEL);if(on)rect(x-3.5,366,x+3.5,376,GOLD)}}
  else{const x=fx(now);rect(x-1,337,x+1,405,WHITE)}c.restore();
  // The line about what is under the cursor
  const y=414;
  if(cut){const L=cut.e-cut.s;text(`${clock(cut.s)} to ${clock(cut.e)}`,30,y,14,VALUE);text(`${(L/60).toFixed(1)} seconds`,150,y+1,13);text(`Moving the ${cut.end?'end':'start'}`,606,y+1,13,LABEL,{al:1})}
  else if(m){let x=text(clock(now),30,y,14,WHITE)+12;
    if(m.clip)text(`Your clip   the ${Math.round((m.e-m.s)/60)} seconds before you pressed`,x,y,14,VALUE,{fit:600-x});
    else if(m.sd)text(`${NAME[byPort[m.d].ch]} falls`,x,y,14,mix(PC[m.d],WHITE,.45));
    else{const k=m.k;x=text(NAME[byPort[k.a].ch],x,y,14,mix(PC[k.a],WHITE,.45))+10;x=text(`${k.p0} to ${k.p1}%`,x,y,14,WHITE)+12;x=text(`${k.m.length} hit${k.m.length>1?'s':''}`,x,y,14,LABEL)+12;const last=MOVE[k.m[k.m.length-1][1]]||'a move';text(k.kill?`Takes the stock with ${last}`:`Ends with ${last}`,x,y,14,k.kill?VALUE:LABEL,{fit:600-x})}}
  else text(clock(now)+' / '+clock(LAST),30,y,14,WHITE);
  if(!cut){const s=[];if(speed!=1)s.push('speed x'+(speed<1?'1/'+1/speed:speed));if(zoom==2)s.push('frame '+(now-FIRST|0));if(s.length)text(s.join('   '),606,y+15,11,VALUE,{al:1,sk:0})}
  if(zoom==2&&!cut){let x=30;for(const p of P){const k=kind(at(p.act,now)[1]);x=text(NAME[p.ch]+':',x,y+15,11,mix(PC[p.port],WHITE,.45),{sk:0})+5;x=text(KNAME[k]||'moving',x,y+15,11,k?mix(KCOL[k],WHITE,.35):LABEL,{sk:0})+18}}
  else if(!cut&&!m)text(`${moments.length} moments: ${moments.filter(q=>q.k&&q.k.kill).length} kills, ${moments.filter(q=>q.k&&!q.k.kill).length} combos, ${moments.filter(q=>q.clip).length} clips`,30,y+15,11,DIM,{sk:0});
  hints(cut?[['L R','Start or end'],['Left Right','Move it'],['C','One frame'],['A','Use it'],['B','Cancel']]:[['A',play?'Pause':'Play'],['Up Down','Moments'],['X','Cut out'],['Z',zoom==2?'Whole match':'Zoom'],['C','Frame, speed']],446);
  if(win)window_();
  if(fade){const k=Math.min(1,(T-fade.t)/20);rect(0,0,640,480,[0,0,0],k*.94);if(k==1){text('Training CE opens on this frame',320,180,24,WHITE,{al:.5});text(`You play ${NAME[fade.you.ch]}. ${NAME[fade.he.ch]} ${fade.other?'stands still.':'repeats the match.'}`,320,222,18,VALUE,{al:.5});text('B  Back to the replay',320,270,14,LABEL,{al:.5})}}
}
function window_(){const k=Math.min(1,(T-win.t+1)/9),x0=150,x1=490,y0=118,y1=292;rect(0,0,640,480,[0,0,0],.45*k);
  c.save();c.translate(320,205);c.scale(k,k);c.translate(-320,-205);
  rr(x0,y0,x1,y1,12);c.fillStyle='rgba(6,4,20,.96)';c.fill();c.strokeStyle='rgb(14,210,65)';c.lineWidth=4;c.stroke();
  text('Use this part',x0+16,y0+9,18,WHITE,{sk:.18});text(`${((cut.e-cut.s)/60).toFixed(1)} seconds`,x1-16,y0+12,13,VALUE,{al:1});
  win.rows.forEach((r,i)=>{const y=y0+37+i*25+(i>1?6:0),on=i==win.i;if(on){rr(x0+9,y-2,x1-9,y+19,8);c.fillStyle='rgb(255,204,51)';c.fill()}
    const col=on?[50,32,0]:WHITE,o={sh:on?0:1};text(r,x0+20,y+1,15,col,o);
    const v=i==0?NAME[P[win.you].ch]:i==1?(win.other?'Stands still':'Repeats the match'):'';if(v)text((on?'< ':'')+v+(on?' >':''),x1-20,y+1,15,on?[50,32,0]:VALUE,{al:1,sh:on?0:1})});
  c.restore()}
FONT['<']=FONT['<']||FONT['('];
// ---- time and input
function tick(){T++;if(box)box.t++;if(play&&!win&&!fade){now=Math.min(LAST,now+speed);if(now>=LAST)play=false;if(zoom)aim()}view0+=(want0-view0)*.25;view1+=(want1-view1)*.25;if(Math.abs(view0-want0)<.5&&Math.abs(view1-want1)<.5){view0=want0;view1=want1}}
let prev=0;function loop(t){acc+=Math.min(100,t-(prev||t));prev=t;while(acc>=16.6){pads();tick();acc-=16.667}draw();requestAnimationFrame(loop)}
const KEY={ArrowLeft:'left',ArrowRight:'right',ArrowUp:'up',ArrowDown:'down',a:'a',Enter:'a',s:'b',b:'b',Escape:'b',x:'x',z:'z',',':'fl','.':'fr','[':'slow',']':'fast',q:'l',w:'r'};
function marks(){const g=document.getElementById('go');if(!g)return;g.innerHTML=[['v','time','Timeline'],['v','net','Online match'],['v','p4','Match with a port 4 player'],['c','','Press the clip button'],['s','photo','Sound: camera'],['s','select','Sound: select'],['s','move','Sound: cursor']].map(([k,v,n])=>`<button data-k="${k}" data-v="${v}" aria-pressed="${k=='v'?v==view:k=='s'&&v==sound}">${n}</button>`).join('')}
marks();document.getElementById('go').onclick=e=>{const d=e.target.dataset;if(!d.k)return;wake();if(d.k=='v')show(d.v);else if(d.k=='c'){if(view=='time')show('net');clip()}else{sound=d.v;marks();buf[sound]?ding(sound):setTimeout(()=>buf[sound]&&ding(sound),150)}e.target.blur?.()};
KEY.c='clip';onkeydown=e=>{wake();const b=KEY[e.key.length>1?e.key:e.key.toLowerCase()];if(b){e.preventDefault();press(b)}};
const PADB=['a','x','b','','l','r','','z','','','','','up','down','left','right'];let was={};
function pads(){const g=[...(navigator.getGamepads?.()||[])].find(Boolean);if(!g)return;const n={};g.buttons.forEach((b,i)=>{if(PADB[i]&&b.pressed)n[PADB[i]]=1});const[a,b,cx,cy]=g.axes;if(a<-.5)n.left=1;if(a>.5)n.right=1;if(b<-.5)n.up=1;if(b>.5)n.down=1;if(cx<-.5)n.fl=1;if(cx>.5)n.fr=1;if(cy<-.5)n.fast=1;if(cy>.5)n.slow=1;for(const k in n){was[k]=(was[k]||0)+1;if(was[k]==1||was[k]>22&&was[k]%5==0&&'left right fl fr'.includes(k))press(k)}for(const k in was)if(!n[k])delete was[k]}
const pos=e=>{const r=cv.getBoundingClientRect();return[(e.clientX-r.left)*640/r.width,(e.clientY-r.top)*480/r.height]};let drag=false;
cv.onpointerdown=e=>{wake();if(view!='time')return;const[x,y]=pos(e);if(!win&&!fade&&y>335&&y<411&&x>20){drag=true;cv.setPointerCapture(e.pointerId);go(view0+(view1-view0)*(x-X0)/(X1-X0))}};
cv.onpointermove=e=>{if(drag)go(view0+(view1-view0)*(pos(e)[0]-X0)/(X1-X0))};cv.onpointerup=()=>drag=false;
let auto=true;Promise.all([page,fontImg,live,...Object.values(icon)].map(i=>i.decode())).then(()=>{if(auto)requestAnimationFrame(loop)});
// For checks: TEST('x',20,'a') presses and steps without the clock.
window.TEST=async(...s)=>{auto=false;for(const q of s)typeof q=='number'?Array.from({length:q},tick):press(q);shot(now);await new Promise(r=>setTimeout(r,60));draw()};
