"use strict";
// The New room window with two tabs, Presets and Rules, over the lobby mockup (app.js). The rows and names are the program's own
// (lobby_screen.cpp kNewRoomLabel); "Stage choice" is left out: the room reads Stage selection only.
{const set=(k,o)=>{NR.find(r=>r[0]===k)[2]=o};
set("gm",["Normal","Stamina Mode","Super Sudden Death","Giant Melee","Tiny Melee","Invisible Melee","Single-Button Melee","Lightning Melee","Slo-Mo Melee","Fixed-Camera Mode","War Mode","Tennis Mode"]);
set("ss",["Any","Random","Ordered","Turns","Loser's pick","Strike"]);set("set",["Off","Best of 3","Best of 5","First to 3","First to 5","First to 10"]);
set("wn",["Winner stays","Winner leaves",...[2,3,4,5,6,7,8,9].map(n=>"Leaves after "+n+" wins"),"Owner stays"]);
NR.splice(NR.findIndex(r=>r[0]==="sc"),1);NR.splice(NR.length-1,0,["save","Save as a preset"])}
const LEGAL=["Yoshi's Story","Fountain of Dreams","Pokemon Stadium","Battlefield","Final Destination","Dream Land"];
const base=()=>{const d=newDraft();d.rs=STG.map(s=>LEGAL.includes(s)?1:0);return d};
const copyRules=(to,v)=>{const b=base();for(const k in b)if(k!=="name"){const q=v[k]===undefined?b[k]:v[k];to[k]=Array.isArray(q)?q.slice():q}return to};
const BUILT=[
 {h:"STANDARD"},{n:"Standard",v:{},say:"4 stocks, 8 minutes."},
 {n:"Doubles",v:{tb:1},say:"Two teams, 4 stocks, 8 minutes."},
 {h:"SETS"},{n:"Best of 3",v:{set:1,pt:2},say:"Strike the stages. First to 2 games."},
 {n:"Best of 5",v:{set:2,pt:2},say:"Strike the stages. First to 3 games."},
 {n:"First to 10",v:{set:5,pt:2},say:"A long set between two players."},
 {n:"Doubles best of 3",v:{set:1,tb:1},say:"Two teams. First to 2 games."},
 {h:"ROTATIONS"},{n:"Winner stays",v:{pt:2},say:"The loser goes to the end of the line."},
 {n:"Three and out",v:{pt:2,wn:3},say:"Three wins in a row, then you leave."},
 {n:"Owner stays",v:{pt:2,wn:10},say:"Everyone takes turns against you."},
 {n:"Doubles rotation",v:{tb:1},say:"The losing team goes to the line."}];
const MINE=[{n:"Friday stamina",v:{gm:1,tm:0,ss:1},own:1},{n:"Iron man",v:{st:9,tm:20,pt:2,wn:10},own:1}];
const list=()=>[...BUILT,{h:"YOURS"},...MINE,{n:"+ New preset",add:1}];
let lastUsed=1;
const sayOf=p=>p.add?"Make a preset of your own.":p.say||"Your own preset.";
const ruleLine=d=>["Time ","Stock "+d.st,"Coin","Bonus"][d.mode].trim()+(d.mode===3?"":"  "+(d.tm?d.tm+":00":"no limit"));
function card(p){const b=base(),d=copyRules(base(),p.v),o=k=>NR.find(r=>r[0]===k),val=k=>nrVal(d,o(k)),L1=[];
 const add=(n,v,k)=>L1.push([n,v,k.some(q=>String(d[q])!==String(b[q]))]);
 if(d.gm)add("Game mode",val("gm"),["gm"]);add("Rules",ruleLine(d),["mode","st","tm"]);
 add("Team Battle",val("tb"),["tb"]);add("Set",val("set"),["set"]);
 if(d.set){add("Stages","Struck each game",["set"]);add("Set stages",val("sg"),["sg"]);add("Salty runback",val("rb"),["rb"])}
 else{add("Stages",val("ss"),["ss"]);if(d.ss===1||d.ss===2)add("Random stages",val("rs"),["rs"])}
 add("Ports",String(d.pt),["pt"]);add(d.set?"After the set":"Who plays next",val("wn"),["wn"]);
 if(d.hc)add("Handicap",val("hc"),["hc"]);if(d.dr!==10)add("Damage ratio",val("dr"),["dr"]);if(d.sk)add("Skip results","On",["sk"]);
 if(d.fs)add("First strike",val("fs"),["fs"]);if(!d.sp)add("Spectators","Off",["sp"]);if(!d.jn)add("Joining","Closed",["jn"]);return L1}
const BACK=[.055,.055,.085];   // the window's own dark, for the changes between its pages
const veil=(x0,y0,x1,y1,a)=>{if(a>0)rects(-1,[[x0,y0,x1,y1]],[...BACK,a],{z:.35})};
const WX0=54,WX1=586;
function tabsOf(m){const w=150,X=[166,324],y=122,u=ease(Math.min(1,m.tt/8)),to=X[m.tab],fr=X[1-m.tab],x=m.tt>8?to:fr+(to-fr)*u;
 ["Presets","Rules"].forEach((s,i)=>{rects(-1,[[X[i],y-10,X[i]+w,y+10]],i===m.tab?[.2,.17,.13,1]:[.08,.08,.11,1]);nineT(S4.models[12][15].d[0].tex[0].im,X[i]-1,y-11,X[i]+w+1,y+11,4.9,.6,i===m.tab?[.95,.75,.3,1]:[.4,.4,.45,1]);TM(s,X[i],y,.5,.56,{bw:w,al:1,col:i===m.tab?RGB.w:RGB.grey})});
 rects(-1,[[x+6,y+7,x+w-6,y+9]],RGB.gold);TM("L",146,y,.46,.52,{bw:14,al:1,col:m.tab?RGB.gold:RGB.dim});TM("R",480,y,.46,.52,{bw:14,al:1,col:m.tab?RGB.dim:RGB.gold})}
function presetsPage(m){const I=list(),S=m.P,p=I[S.cur];keep(S,11,I.length);if(S.cur===1)S.top=0;
 rows(66,312,152,21.6,.64,I.map(q=>q.h?{h:q.h}:{n:q.n,g:q.add}),S.cur,S.top,11);more(70,392,S.top,I.length-S.top-11);
 const x0=322,x1=574,t=S4.models[12][15].d[0].tex[0].im;rects(-1,[[x0+2,144,x1-2,394]],[.04,.04,.065,.9]);nineT(t,x0,142,x1,396,7,.6,[.62,.62,.66,1]);
 TC(p.add?"New preset":p.n,x0+12,161,.62,.7,{bw:x1-x0-24,fit:1,col:RGB.gold});rects(-1,[[x0+10,175,x1-10,176.2]],[.6,.6,.64,.8]);
 if(p.add){["Set every rule as you like,","give it a name, and it stays","on this PC for the next room."].forEach((s,i)=>TC(s,x0+12,196+i*18,.42,.48,{bw:x1-x0-24,fit:1,col:[.78,.78,.85,1]}))}
 else{const L1=card(p);L1.forEach(([n,v,on],i)=>{const y=191+i*17.4;TC(n,x0+12,y,.4,.46,{bw:104,fit:1,col:RGB.grey});TC(v,x0+118,y,.42,.48,{bw:x1-x0-130,fit:1,al:2,col:on?RGB.gold:RGB.w})});
  TC(p.own?"Yours, kept on this PC":"Gold: different from Standard",x0+12,384,.31,.35,{bw:x1-x0-24,al:1,col:RGB.grey})}
 veil(x0+4,146,x1-4,392,1-Math.min(1,S.ct/6))}
function rulesPage(m,edit){const it=NR.filter(r=>!edit||r[0]!=="save").map(r=>r[0]==="h"?{h:r[1]}:{n:edit&&r[0]==="name"?"Preset name":edit&&r[0]==="next"?"Save preset":r[1],v:nrVal(m.d,r),ar:!!r[2],g:r[0]==="next"});
 const S=m.R,n=edit?12:11,y=edit?125:152;keep(S,n,it.length);if(S.cur===1)S.top=0;rows(130,510,y,21.6,.64,it,S.cur,S.top,n,170);more(134,392,S.top,it.length-S.top-n)}
const nrOld=nrVal;nrVal=function(d,r){return r[0]==="save"?undefined:nrOld(d,r)};
MW.room=m=>{if(!m.P){m.P={cur:Math.min(lastUsed,list().length-1),top:0,ct:99};m.R={cur:1,top:0};m.tab=0;m.tt=99;copyRules(m.d,{})}
 const ok=modal(WX0,86,WX1,409,"NEW ROOM - "+m.d.name);if(ok){const sh=m.tt<4?1-m.tab:m.tab;if(sh)rulesPage(m);else presetsPage(m);
  veil(62,136,578,404,m.tt<4?m.tt/4:1-Math.min(1,(m.tt-4)/6));tabsOf(m)}
 if(m.tab===0){const p=list()[m.P.cur];return[sayOf(p),p.add?[["A","New preset"],["R","Rules"],["B","Back"]]:[["A","Use"],["X","Change"],["Y",p.own?"Edit":"Copy"],["B","Back"]]]}
 const k=NR[m.R.cur][0];return["Set the room's rules.",[["A",k==="name"?"Type":k==="rs"?"Choose":k==="save"?"Save":"Next"],["START","Port"],["L","Presets"],["B","Back"]]]};
MW.preset=m=>{if(modal(112,86,528,409,m.at<0?"NEW PRESET":"EDIT PRESET"))rulesPage(m,1);const k=NR[m.R.cur][0];
 return[m.at<0?"Set the preset's rules.":"Change the preset's rules.",[["A",k==="name"?"Type":k==="rs"?"Choose":m.R.cur===editEnd()?"Save":"Next"],["START","Save"],["B","Back"]]]};
MW.mypreset=m=>{if(modal(210,170,430,300,m.p.n))["Edit preset","Delete preset"].forEach((n,i)=>rows(224,416,214+i*34,30,.8,[{n}],m.cur===i?0:-1,0,1));return["Edit or delete this preset?",[["A","Choose"],["B","Back"]]]};
const editEnd=()=>NR.length-2;   // the editor hasn't Save as a preset: its Save row is one earlier
// More in the group than the room has ports: the first take the ports, the rest wait in the room's line.
function toPort(m){const d=m.d,all=picks(),rest=all.slice(d.pt);close();
 openPort({q:rest,n:d.name,r:(d.tb?"Teams  ":"")+(d.set?NR.find(r=>r[0]==="set")[2][d.set]:ruleLine(d)),play:0,p:Array(d.pt).fill(0),size:d.pt,tm:d.tb,fresh:1});G.need=all.slice(0,d.pt);}
const typed=(m,title,v,done)=>openKeys(title,v,16,s=>{done(s);go("lobby")},()=>go("lobby"));
const freeName=n=>{const all=[...BUILT,...MINE].map(p=>p.n);if(!all.includes(n))return n;for(let i=2;;i++)if(!all.includes(n+" "+i))return n+" "+i};
function savePreset(d,name,at){const p={n:name,v:copyRules({},d),own:1};if(at<0){MINE.push(p);at=MINE.length-1}else MINE[at]=p;note("Preset "+name+" saved.");return BUILT.length+1+at}
function rowsPress(m,b,ud,lr,edit){const S=m.R,R=NR.filter(r=>!edit||r[0]!=="save"),N=R.length;if(ud){do S.cur=(S.cur+ud+N)%N;while(R[S.cur][0]==="h");G.pul=10}
 const[k,,o]=R[S.cur],d=m.d;if(lr&&o)d[k]=typeof o[0]==="number"?step(d[k],lr,o[0],o[1]):step(d[k],lr,0,o.length-1);
 if(b==="a"){if(k==="name")typed(m,edit?"Name the preset.":"Name the room.",d.name,v=>{if(v.trim())d.name=v});else if(k==="rs")open("stages",{d});else if(k==="next"||k==="save")return k;else{do S.cur++;while(R[S.cur][0]==="h");G.pul=10}}}
const pressOld=pressModal;pressModal=function(b){const m=top_(),ud=b==="up"?-1:b==="down"?1:0,lr=b==="left"?-1:b==="right"?1:0;if(!m||!["room","preset","mypreset"].includes(m.k))return pressOld(b);
 if(m.t<9)return;if(lr){if(lr>0)G.ar=5;else G.al=5}
 if(m.k==="mypreset"){if(ud){m.cur^=1;G.pul=10}if(b==="b")close();else if(b==="a"){close();const R=top_(),at=MINE.indexOf(m.p);if(m.cur===0)editPreset(at,m.p.v,m.p.n);else G.box={kind:"ask",h:"Delete "+m.p.n+"?",sel:1,yes:()=>{MINE.splice(at,1);R.P.cur=Math.min(R.P.cur,list().length-1);R.P.ct=0;note(m.p.n+" deleted.")}}}return}
 if(m.k==="preset"){const q=rowsPress(m,b,ud,lr,1);if(b==="b")close();else if(b==="start"||q){if(!m.d.name.trim())return;const at=savePreset(m.d,m.at<0?freeName(m.d.name):m.d.name,m.at);close();const R=top_();R.P.cur=at;R.P.ct=0}return}
 if(!m.P)return;const flip=t=>{if(m.tab!==t&&m.tt>=10){m.tab=t;m.tt=0;G.pul=10}};
 if(b==="l")return flip(0);if(b==="r")return flip(1);
 if(m.tab===1){const q=rowsPress(m,b,ud,lr);if(b==="b")close();else if(b==="start"||q==="next")toPort(m);
  else if(q==="save")typed(m,"Name the preset.","",v=>{if(!v.trim())return;m.P.cur=savePreset(m.d,freeName(v),-1);m.P.ct=0;m.tab=0;m.tt=0});return}
 const I=list(),S=m.P;if(ud){do S.cur=(S.cur+ud+I.length)%I.length;while(I[S.cur].h);S.ct=0;G.pul=10}const p=I[S.cur];
 if(b==="b")close();else if(p.add){if(b==="a"||b==="start")editPreset(-1,{},freeName("My preset"))}
 else if(b==="a"||b==="start"){copyRules(m.d,p.v);lastUsed=S.cur;toPort(m)}
 else if(b==="x"){copyRules(m.d,p.v);lastUsed=S.cur;m.R={cur:1,top:0};flip(1)}
 else if(b==="y"){if(p.own)open("mypreset",{p,cur:0});else editPreset(-1,p.v,freeName(p.n))}};
function editPreset(at,v,n){open("preset",{at,R:{cur:1,top:0},d:copyRules({name:n},v)})}
const tickOld=tick;tick=function(){for(const m of G.ms)if(m.k==="room"&&m.P){m.tt++;m.P.ct++}tickOld()};
