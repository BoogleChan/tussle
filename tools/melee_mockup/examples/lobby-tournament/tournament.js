"use strict";
// Tournament mode in the lobby, over the lobby mockup (app.js, presets.js) and the rules (bracket.js). The bracket is vanilla's
// (gmtoulib.c): 4.5-wide yellow lines, red along the winner's way, stock icons on the line ends. Its movements are vanilla's too:
// both heads climb to the bar when their match starts, the winner slides to the middle, the loser goes back down.
const AI=[];                                         // the Phillips, drawn as players are
const TN={on:0,T:null,E:[],who:[],f:"btn",c:0,top:0,b:0,mv:-1,pg:0,sel:-1,rd:0,z:1,Z:1,cx:0,cy:0,tk:0,left:new Set(),speed:1};
const FMT=["Single elimination","Double elimination","Round robin","Swiss","Pools, then bracket"];
const SETN=["Single game","Best of 3","Best of 5","First to 3","First to 5","First to 10"],NEED=[1,2,3,3,5,10];
const TOPS=[0,64,48,32,24,16,12,8,6,4,3,2];           // where the longer sets can begin
const TS={};const TS0={fmt:1,reset:1,third:1,rd:0,tw:0,pool:4,adv:2,after:0,ent:0,sd:0,fill:0,pv:0,rules:0,set:1,from:11,fset:2,rm:0,ns:3,fr:1};Object.assign(TS,TS0);
const LEVELS=["Auto","Basic","Bronze","Silver","Gold","Platinum","Diamond","Master","GM","Super GM"],LV=[7.5,3,1,2,3,4,5,6,7,8];
const NOLEVEL=[5,4,10,23,13,3,22,18];                // the fighters no skill level's AI plays (Bowser, Kirby, Mewtwo, Pichu, Pikachu, G&W, Roy, Zelda)
const RULESETS=()=>[...BUILT.filter(p=>!p.h&&!p.v.tb),...MINE];
const ON=["Off","On"];
// key, name, choices or [from, to], when it is shown, what it says while chosen
const SET=[["h","FORMAT"],["fmt","Format",FMT,,["Lose once and you are out.","Lose twice and you are out.","Everyone plays everyone.","You play others with your score.","Small groups first, then a bracket."]],
 ["reset","Final again if needed",ON,t=>t.fmt===1||t.fmt===4&&t.after===0,["One final decides it.","The unbeaten player must lose twice too."]],
 ["third","Third place match",ON,t=>t.fmt===0||t.fmt===4&&t.after===1,"The semifinals' losers play for third."],
 ["rd","Rounds",["By itself","3","4","5","6","7"].map(s=>s),t=>t.fmt===3,"By itself: enough for one unbeaten player."],
 ["tw","Everyone meets",["Once","Twice"],t=>t.fmt===2,"How often each pair plays."],
 ["pool","Players in a pool",[3,8],t=>t.fmt===4,"Each pool is a small round robin."],["adv","Go on from a pool",[1,4],t=>t.fmt===4,"How many of each pool reach the bracket."],
 ["after","The bracket",["Double elimination","Single elimination"],t=>t.fmt===4,"The bracket after the pools."],
 ["h","ENTRANTS"],["ent","Who plays",["Everyone here","Those who enter"],,["All players in the lobby are in.","Each player enters by hand."]],
 ["sd","Seeding",["Random","By hand"],,["Drawn when you start.","You put the players in order."]],["fill","Fill with Phillips to",["Off","4 players","8 players","16 players","32 players","64 players"],,"Empty places go to Phillips."],
 ["ai","Phillips"],["pv","Phillip against Phillip",["Decide at once","Play it"],,["Drawn by strength, as Melee does with CPUs.","A PC here plays it. Anyone can watch."]],
 ["h","MATCHES"],["rules","Rules",()=>RULESETS().map(p=>p.n),,"A preset. Its own set length isn't used."],["set","Set",SETN,,"How long a set is."],
 ["from","Longer set from",TOPS.map(n=>n?"Top "+n:"Off"),t=>t.fmt<2||t.fmt===4,["Every set is the same length.",...TOPS.slice(1).map(n=>n===2?"Only the final is longer.":"Longer once "+n+" players are left.")]],["fset","Longer set",SETN,t=>t.from>0&&(t.fmt<2||t.fmt===4),"How long those sets are."],
 ["h","ROOMS"],["rm","Matches at once",["All","1","2","3","4","5","6","7","8"],,["Every match starts when both are free."]],
 ["ns","Time to show up",["No limit","1 minute","2 minutes","3 minutes","5 minutes","10 minutes"],,"Who isn't there by then loses the set."],["fr","Rooms while you wait",ON,,["Only the tournament's matches.","Anyone can make rooms between matches."]],
 ["ok","Done"]];
const opts=o=>typeof o==="function"?o():o;
const shown=()=>{const l=SET.filter(r=>!r[3]||r[3](TS));return l};
const setVal=r=>r[0]==="ai"?(n=>n?n+(n>1?" of them":""):"Add one")(TN.E.filter(e=>e.ai).length):!r[2]?undefined:typeof opts(r[2])[0]==="number"?String(TS[r[0]]):opts(r[2])[TS[r[0]]];
const sayRow=r=>{const s=r[4],v=TS[r[0]];return Array.isArray(s)?s[Math.min(v,s.length-1)]:s||(r[0]==="ai"?"AI players that fill the bracket.":"Back to the lobby's settings.")};
function turnMode(){if(TN.T&&!TN.T.over){note("The tournament is still going.");return}TN.on^=1;if(TN.on)sync2()}
const openSetup=()=>{if(TN.T&&!TN.T.over){note("The tournament has started.");return}open("tset",{cur:1})};
MW.tset=m=>{const L_=shown(),it=L_.map(r=>r[0]==="h"?{h:r[1]}:{n:r[1],v:setVal(r),ar:!!r[2],g:r[0]==="ok"});m.cur=Math.min(m.cur,it.length-1);
 if(modal(112,86,528,409,"TOURNAMENT")){keep(m,12,it.length);if(m.cur===1)m.top=0;rows(130,510,125,21.6,.64,it,m.cur,m.top,12,176);more(134,392,m.top,it.length-m.top-12)}
 const k=L_[m.cur][0];return[sayRow(L_[m.cur]),[["A",k==="ai"?"Add":k==="ok"?"Done":"Next"],["X","Defaults"],["B","Done"]]]};
// ---------------------------------------------------------------- the entrants
const aiName=e=>e.pre<10?LEVELS[e.pre]:PROS[e.pre-10];
const PROS=["Zain","Mang0","aMSa","Hungrybox","Cody","Plup"];
const LIKES=[...LEVELS,...PROS.map(p=>"Like "+p)];
const inIt=()=>TN.E.filter(e=>!e.sit);
// the list follows the lobby: who comes in goes to its end, who leaves goes out
function sync2(){if(TN.T&&!TN.T.over)return;TN.E=TN.E.filter(e=>e.ai||pl(e.n));for(const p of L.players)if(!TN.E.some(e=>e.n===p.n)&&p.st!=="Invited"){const i=TN.E.findIndex(e=>e.ai),e={n:p.n,sit:TS.ent===1&&p.n!==ME&&!["Ann","Bob","Dee","Hal","Cid"].includes(p.n)?1:0};TN.E.splice(i<0?TN.E.length:i,0,e)}   // people before Phillips
 const want=[0,4,8,16,32,64][TS.fill];TN.E=TN.E.filter(e=>!e.fill);while(inIt().length<want)addAI({c:FILL[TN.E.filter(e=>e.fill).length%FILL.length],k:0,pre:0},1);
 AI.length=0;let k=0;for(const e of TN.E)if(e.ai){k++;e.n="Phillip "+k;AI.push({n:e.n,c:e.c,k:e.k,col:[150,150,165],ai:1})}TN.E.sort((a,b)=>(a.sit||0)-(b.sit||0));TN.c=Math.max(0,Math.min(TN.c,TN.E.length-1))}
const FILL=[2,19,9,24,16,0,8,12,14,21];
function addAI(d,fill){TN.E.push({ai:1,n:"Phillip ?",c:d.c,k:d.k,pre:d.pre,fill})}
const typeOf=e=>e.sit?"Sits out":e.ai?CN[e.c]+", "+LIKES[e.pre]:e.n===ME?"You":gm(e.n)&&gm(e.n).local?"This PC":(pl(e.n)||{}).st==="Away"?"Away":"";
const matchCount=n=>{if(n<2)return 0;const f=TS.fmt;if(f===0)return n-1+(TS.third&&n>3?1:0);if(f===1)return 2*n-2;if(f===2)return n*(n-1)/2*(TS.tw+1);if(f===3){const r=roundsOf(n);return Math.floor(n/2)*r}const T=TOUR.create(n,ruleOf());let a=T.M.length;const q=T.pools.reduce((s,p)=>s+Math.min(p.length,TS.adv),0);return a+(TS.after?q-1+(TS.third&&q>3?1:0):2*q-2)};
const roundsOf=n=>Math.min(TS.rd?TS.rd+2:Math.max(1,Math.ceil(Math.log2(Math.max(2,n)))),n-1+(n%2));
const ruleOf=()=>({fmt:TS.fmt,third:TS.third,reset:TS.reset,rounds:TS.rd?TS.rd+2:0,twice:TS.tw,pool:TS.pool,adv:TS.adv,dbl:TS.after===0});
const minimum=()=>TS.fmt===4?TS.pool+2:2;
const BTN=()=>TN.T&&TN.T.over?["See the results",...(G.host?["New tournament"]:[])]:G.host?["Start the tournament","Add a Phillip",TS.sd?"Mix the order":"Take everyone in","Settings"]:TS.ent?[TN.E.find(e=>e.n===ME&&!e.sit)?"Leave it":"Enter"]:[];
const VR=13;
function entrants(){sync2();const N=inIt().length,E=TN.E;if(win(54,86,334,409,"ENTRANTS",N+(N===1?" player":" players"))){const S=TN;S.top=Math.max(0,Math.min(S.top,E.length-VR));if(S.c<S.top)S.top=S.c;if(S.c>=S.top+VR)S.top=S.c-VR+1;let seed=0;
  E.forEach((e,i)=>{if(!e.sit)seed++;const r=i-S.top;if(r<0||r>=VR)return;const y=121+r*20.3,q=pl(e.n)||{c:-1,k:0},on=S.f==="list"&&S.c===i,up=S.mv===i,a=e.sit?.45:1;
   rects(-1,[[62,y-9.4,326,y+9.4]],up?[.36,.26,.05,.95]:[0,0,0,.72]);TC(e.sit?"-":TS.sd?String(seed):"?",64,y,.4,.46,{bw:24,al:1,col:e.sit?RGB.dim:TS.sd?RGB.gold:RGB.grey});stock(q.c,q.k,92,y,17,a);
   TC(nm(e.n),115,y,.44,.5,{bw:94,fit:1,col:e.sit?RGB.dim:e.n===ME?RGB.gold:e.ai?[.72,.78,.95,1]:RGB.w});TC(typeOf(e),212,y,.36,.42,{bw:108,al:2,fit:1,col:RGB.grey});if(on)cursor((wx(62)+wx(326))/2,wy(y),264*PX,18.8*PX)});
  const d=E.length-S.top-VR;more(66,396,S.top,d);if(!E.length)TC("Nobody yet.",62,220,.5,.56,{bw:264,al:1,col:RGB.grey})}
 if(win(340,86,586,G.host||TN.T?272:330,"FORMAT",""))summary(352,574,121);
 const B=BTN();B.forEach((n,i)=>{if(G.win>i*3+4)rows(340,586,G.host||TN.T&&TN.T.over?290+i*31:350,30,.86,[{n,g:i===0}],S_(i),0,1)});
 if(!G.host&&!(TN.T&&TN.T.over))TC(TS.ent?"":"Everyone here plays.",344,350,.44,.5,{bw:238,al:1,col:RGB.grey});if(!G.host)TC("Waiting for "+owner()+" to start it.",344,392,.38,.44,{bw:238,al:1,fit:1,col:RGB.grey});
 header(S_say())}
const S_=i=>TN.f==="btn"&&TN.b===i?0:-1;
const S_say=()=>G.note?G.note.s:TN.mv>=0?"Choose the new place.":TN.T&&TN.T.over?"The tournament is over.":inIt().length<minimum()?"It needs "+minimum()+" players.":!G.host?TN.E.some(e=>e.n===ME&&!e.sit)?"You are in.":"Enter the tournament?":TN.f==="list"?TS.sd?"First seed on top.":"Who plays?":"Set up the tournament.";
function summary(x0,x1,y0){const n=inIt().length,L1=[["Format",FMT[TS.fmt]]];const long=TS.from&&(TS.fmt<2||TS.fmt===4);
 if(TS.fmt===3)L1.push(["Rounds",String(roundsOf(Math.max(2,n)))]);if(TS.fmt===4)L1.push(["Pools",Math.max(2,Math.ceil(n/TS.pool))+", "+TS.adv+" go on"]);
 L1.push(["Matches",n<minimum()?"-":(TS.fmt===1||TS.fmt===4&&!TS.after?"About ":"")+matchCount(n)],["Set",SETN[TS.set]]);if(long)L1.push(["From top "+TOPS[TS.from],SETN[TS.fset]]);
 L1.push(["Rules",(RULESETS()[TS.rules]||RULESETS()[0]).n],["At once",TS.rm?String(TS.rm)+(TS.rm>1?" matches":" match"):"Every match"],["Seeding",TS.sd?"By hand":"Random"]);
 L1.forEach(([a,b],i)=>{const y=y0+i*18;TC(a,x0,y,.4,.46,{bw:86,fit:1,col:RGB.grey});TC(b,x0+90,y,.42,.48,{bw:x1-x0-90,al:2,fit:1})})}
const nowE=()=>TN.E[TN.c];
MW.entrant=m=>{const h=38+m.o.length*26,y=Math.min(395-h,Math.max(100,m.y));if(modal(150,y,350,y+h,nm(m.n)))rows(162,338,y+40,26,.74,m.o.map(n=>({n})),m.cur,0,9);return[null,[["A","Choose"],["B","Back"]]]};
// a Phillip: a fighter, who he plays like, how many
const aiRows=d=>[{n:"Character",v:CN[d.c]},{n:"Costume",v:"Costume "+(d.k+1),ar:1},{n:"Plays like",v:LIKES[d.pre].replace("Like ",""),ar:1},...(d.at>=0?[]:[{n:"How many",v:String(d.n),ar:1}]),{n:d.at>=0?"Done":d.n>1?"Add them":"Add him",g:1}];
MW.phil=m=>{const d=m.d,R=aiRows(d);if(modal(100,110,540,372,d.at>=0?"CHANGE A PHILLIP":"ADD A PHILLIP",inIt().length+" / 64")){portrait(d.c,d.k,114,142,166,[.36,.36,.42]);TC(CN[d.c],112,334,.46,.52,{bw:132,al:1,fit:1});TC(LIKES[d.pre],112,352,.38,.44,{bw:132,al:1,col:RGB.gold});rows(258,528,164,31,.86,R,m.cur,0,9,108);
  const bad=d.pre>1&&d.pre<10&&NOLEVEL.includes(d.c);TC(bad?"No AI plays "+CN[d.c]+" at this level.":d.pre===0?"The best AI for each opponent.":d.pre===1?"Learned from people only. Weaker.":d.pre<10?"One AI, 196 MB, for this level.":"Learned to play like "+PROS[d.pre-10]+".",260,330,.38,.44,{bw:266,al:1,fit:1,col:bad?[1,.4,.35,1]:RGB.grey});TC(bad?"Melee's Level 9 CPU plays for him.":"The PC that plays him downloads it.",260,348,.38,.44,{bw:266,al:1,fit:1,col:bad?[1,.4,.35,1]:RGB.grey})}
 return["Choose who he is.",[["A",m.cur===0?"Characters":m.cur===R.length-1?"Done":"Next"],["START",d.at>=0?"Done":"Add"],["B","Back"]]]};
function start(){sync2();const E=inIt();if(E.length<minimum()){note("It needs "+minimum()+" players.");return}if(E.length>64){note("64 players at most.");return}
 G.box={kind:"ask",h:"Start with "+E.length+" players?",sel:0,yes:()=>begin()}}
function begin(){sync2();const E=inIt().slice();if(!TS.sd)shuffle(E);TN.who=E.map(e=>e.n);TN.lv=E.map(e=>e.ai?LV[e.pre]||8:0);TN.like=E.map(e=>e.ai?LIKES[e.pre]:"");TN.T=TOUR.create(E.length,ruleOf());TN.left=new Set();TN.pg=0;TN.rd=0;TN.z=1;TN.Z=1;TN.cam=0;TN.called=-1;L.rooms=[];TN.over=0;
 const m=mine2()||TN.T.M[0];TN.sel=m.id;toPage(m);go("brk")}
let seed_=1;const rnd=()=>{seed_=Math.imul(seed_^seed_>>>15,2246822507)+1013904223|0;return(seed_>>>0)/4294967296};
const shuffle=a=>{for(let i=a.length-1;i>0;i--){const j=Math.floor(rnd()*(i+1));[a[i],a[j]]=[a[j],a[i]]}};
const toTournament=()=>{G.ms=[];if(TN.T&&!TN.T.over)go("brk");else{TN.f="btn";TN.b=0;TN.mv=-1;go("entr")}};
// ---------------------------------------------------------------- the matches run by themselves: rooms, calls, results
const nameOf=e=>e<0?"":TN.who[e],isAI=e=>e>=0&&!!AI.find(q=>q.n===TN.who[e]),me=()=>TN.who.indexOf(ME);
const mine2=()=>TN.T.M.find(m=>TOUR.ready(m)&&m.e.includes(me()));
const isLong=m=>TS.from&&TOUR.top(TN.T,m)>0&&TOUR.top(TN.T,m)<=TOPS[TS.from],setOf=m=>isLong(m)?TS.fset:TS.set;
const NSM=[0,1,2,3,5,10];
function done(m,w,sc){if(!TOUR.report(TN.T,m.id,w,sc))return;m.dt=TN.tk;if(m.at===undefined)m.at=TN.tk-60;const r=L.rooms.find(r=>r.tn===m.id);if(r){r.play=0;r.gone=TN.tk+90}fresh()}
// a match somebody's leaving decided: it moves on the bracket as a played one does
function fresh(){for(const m of TN.T.M){if(m.win>=0&&m.dt===undefined&&!m.bye){m.dt=TN.tk;m.at=TN.tk-60}if(m.win<0&&m.dt!==undefined){m.dt=m.at=undefined;m.room=0;m.gm=undefined}}if(TN.T.over&&!TN.over){TN.over=1;TN.ot=TN.tk}}
function runMatches(){const T=TN.T;TN.tk++;if(!T||T.over){L.rooms=L.rooms.filter(r=>r.gone===undefined||r.gone>TN.tk);return}if(TN.hold)return;
 L.rooms=L.rooms.filter(r=>r.gone===undefined||r.gone>TN.tk);
 const live=T.M.filter(m=>m.room&&m.win<0).length;let free=(TS.rm||16)-live;
 const wait=T.M.filter(TOUR.ready).filter(m=>!m.room).sort((a,b)=>a.no-b.no);
 for(const m of wait){const ai=isAI(m.e[0])&&isAI(m.e[1]);if(ai&&!TS.pv){if(m.q===undefined)m.q=TN.tk+50;else if(TN.tk>=m.q){m.at=TN.tk-60;const w=rnd()*(TN.lv[m.e[0]]+TN.lv[m.e[1]])<TN.lv[m.e[0]]?0:1;m.q=undefined;done(m,w,[0,0]);m.auto=1;break}continue}
  if(m.e.some(e=>T.M.some(o=>o!==m&&o.room&&o.win<0&&o.e.includes(e))))continue;if(free<=0)break;free--;let k=1;while(L.rooms.some(r=>r.no===k))k++;m.room=k;m.sc=[0,0];m.left=NSM[TS.ns]*3600;m.gm=m.e.includes(me())?undefined:TN.tk+200+rnd()*300;if(m.gm!==undefined)m.at=TN.tk+70;
  L.rooms.push({n:"Match "+m.no,no:k,r:SETN[setOf(m)],play:0,p:m.e.map(nameOf),size:2,q:[],tn:m.id})}
 for(const m of T.M){if(!m.room||m.win>=0)continue;const r=L.rooms.find(r=>r.tn===m.id);if(r&&m.at!==undefined&&TN.tk>=m.at&&!r.play)r.play=1;
  if(m.gm===undefined){if(m.left&&--m.left===0){m.dq=1;done(m,m.e[0]===me()?1:0,[0,0]);note("Time is up. You lose this set.");G.ms=G.ms.filter(x=>x.k!=="called")}continue}
  if(TN.tk>=m.gm){const l=e=>isAI(e)?TN.lv[e]:5,p=l(m.e[0])/(l(m.e[0])+l(m.e[1]));m.sc[rnd()<p?0:1]++;const n=NEED[setOf(m)];if(r)r.r=SETN[setOf(m)]+"  "+m.sc.join("-");if(m.sc[0]>=n||m.sc[1]>=n){done(m,m.sc[0]>=n?0:1,m.sc);break}m.gm=TN.tk+(240+rnd()*420)/TN.speed}}
 // your match: called wherever you are in the lobby
 const c=T.over?null:mine2();if(c&&c.room&&!TN.res&&TN.called!==c.id&&(G.scr==="brk"||G.scr==="lobby")&&!G.ms.length&&!G.box&&settled()&&(G.scr!=="brk"||TN.tk>(c.quiet||0))){TN.called=c.id;TN.sel=c.id;toPage(c);open("called",{id:c.id})}}
const clock=t=>{const s=Math.ceil(t/60);return Math.floor(s/60)+":"+String(s%60).padStart(2,"0")};
function duo(m,x0,x1,y,s){const w=(x1-x0)/2;m.e.forEach((e,i)=>{const cx=x0+w*i+w/2,q=e>=0&&pl(nameOf(e));if(q){face(q,cx,y,s,false);TC(nm(nameOf(e)),x0+w*i+6,y+36*s+9,.5*s/.8,.56*s/.8,{bw:w-12,al:1,fit:1,col:nameOf(e)===ME?RGB.gold:RGB.w})}else TC(fromText(m,i),x0+w*i+6,y,.42,.48,{bw:w-12,al:1,fit:1,col:RGB.grey})});TC("VS",x0,y,.5,.56,{bw:x1-x0,al:1,col:RGB.grey})}
MW.called=m=>{const q=TN.T.M[m.id];if(modal(150,120,490,366,"YOUR MATCH",TOUR.roundName(TN.T,q))){duo(q,164,476,184,.9);const L1=SETN[setOf(q)]+", "+(RULESETS()[TS.rules]||BUILT[1]).n;TC(L1,166,253,.42,.48,{bw:308,al:1,fit:1});
  TC(q.left?"Be there in "+clock(q.left)+", or you lose the set.":"Go when you are ready.",166,273,.38,.44,{bw:308,al:1,fit:1,col:q.left&&q.left<1800?[1,.4,.35,1]:RGB.grey});rows(200,440,304,30,.84,[{n:"Go to the match",g:1},{n:"Not yet"}],m.cur,0,2)}return["Your match is ready.",[["A","Choose"],["B","Not yet"]]]};
// ---- the doors: vanilla's TOURNAMENT BATTLE. A Phillip is ready by himself, the other player after a moment, you with START
function goMatch(m){G.ms=[];TN.dt=0;TN.sb=0;TN.go=m.id;TN.df=[0,0];openPortT(m)}
function openPortT(m){G.pr={tn:m.id,p:m.e.map(nameOf),size:2};G.dst=[];go("port")}
function battle(){const m=TN.T.M[TN.go];rects(D.w["TOURNAMENT BATTLE"],titleRect(),[1,1,1,1],{rgb:1});[0,1].forEach(i=>{const x=i?13:-13,e=m.e[i],q=pl(nameOf(e)),ai=isAI(e),st=TN.df[i],f=st<=30?st:Math.min(69,st+20),c=ai?4:i,df={"1,0":c,"2,0":c,"5,0":c};
  m4(12,{f,t:[x,-2.5,null],df,hide:new Set([13])});if(st<22)return;m4(9,{f:ai?4:i,t:[x+.3,10.1,.1]});m4(10,{f:0,t:[x+4.5,3,-.1],hide:new Set([...Array(13).keys()].map(k=>k+1).filter(k=>k!==EMB[q.c]+1))});m4(4,{f:icon(q),t:[x-2.8,4.3,.1],jf:{1:0}});TC(nm(q.n),wxInv(x)-36,wY(-.45),.5,.72,{bw:76,al:1,fit:1});
  if(st<=30&&!ai&&(i?1:1)&&nameOf(e)===ME)m4(8,{f:G.spin,t:[x,-2.5,null]});else if(st<=30&&!ai)TC("Coming",wxInv(x)-36,wY(-4.6),.42,.5,{bw:76,al:1,col:RGB.grey});
  if(ai)TC(TN.like[e],wxInv(x)-36,wY(-4.6),.42,.5,{bw:76,al:1,fit:1,col:RGB.gold})});
 TC(TOUR.roundName(TN.T,m),wxInv(-6.5)+2,wY(3),.4,.46,{bw:wxInv(6.5)-wxInv(-6.5)-4,al:1,fit:1,col:RGB.gold});TC(SETN[setOf(m)],wxInv(-6.5)+2,wY(.8),.4,.46,{bw:wxInv(6.5)-wxInv(-6.5)-4,al:1,fit:1});TC("VS",wxInv(-6.5),wY(-3),.8,.9,{bw:wxInv(6.5)-wxInv(-6.5),al:1})}
function battleTick(){if(G.scr!=="port"||!G.pr||G.pr.tn===undefined||!settled())return;const m=TN.T.M[TN.go];TN.dt++;[0,1].forEach(i=>{const e=m.e[i],ok=nameOf(e)===ME?TN.sb:isAI(e)?TN.dt>50:TN.dt>95;if(TN.df[i]<30)TN.df[i]++;else if(ok&&TN.df[i]<49)TN.df[i]++});
 if(TN.df[0]>=49&&TN.df[1]>=49&&!G.box&&++TN.dw>30){TN.dw=0;const n=NEED[setOf(m)];G.box={kind:"ask",h:"",sel:0,play:1,yes:()=>after2(m,true),no:()=>after2(m,false)}}}
function battlePress(b){if(b==="start"||b==="a"){if(TN.df[0]>=30)TN.sb=1}else if(b==="b"&&TN.sb){if(!TN.dw){TN.sb=0;TN.df[TN.T.M[TN.go].e.indexOf(me())]=30}}else if(b==="b"){const m=TN.T.M[TN.go];go("brk");m.quiet=TN.tk+240}}
function after2(m,won){const n=NEED[setOf(m)],i=m.e.indexOf(me()),w=won?i:1-i,sc=[0,0];sc[w]=n;sc[1-w]=Math.min(n-1,1);TN.sel=m.id;toPage(m);TN.z=TN.Z=1;TN.cam=0;go("brk");m.at=TN.tk-999;TN.res={m,w,sc,t:0}}
// back on the bracket the result shows as vanilla's does: a moment, then the winner moves on
function resTick(){const r=TN.res;if(!r||G.scr!=="brk"||!settled())return;if(++r.t>=30){TN.res=null;done(r.m,r.w,r.sc);TN.called=-1;const nx=mine2();if(nx)nx.quiet=TN.tk+170}}
// ---------------------------------------------------------------- the bracket
const SX=68,RH=72,VX0=54,VX1=586,VY0=50,VY1=322;
const pages=()=>{const T=TN.T,P=[];if(T.pools)T.pools.forEach((p,g)=>P.push({k:"table",g,t:T.pools.length>1?"POOL "+"ABCDEFGHIJKLMNOPQRSTUVWXYZ"[g]:"STANDINGS"}));if(T.o.fmt===3)P.push({k:"table",g:-1,t:"STANDINGS"});if(T.last!==undefined){P.push({k:"tree",br:["W","F","R","T"],w:T.lr!==undefined?"WINNERS":"TOURNAMENT"});if(T.lr)P.push({k:"tree",br:["L"],w:"LOSERS"})}return P};
const page=()=>{const P=pages();TN.pg=Math.min(TN.pg,P.length-1);return P[TN.pg]};
function toPage(m){const P=pages();TN.pg=Math.max(0,P.findIndex(p=>p.k==="tree"?p.br.includes(m.br):m.br==="P"&&(p.g<0||p.g===m.g)));if(m.br==="P")TN.rd=m.rd}
// where everything is: x in lines, a match's bar at its row's top, the lines' lower ends where the matches before have theirs
let LAY=null;function layout(T,br){const key=T.M.length+br.join("")+(T.again!==undefined?T.M[T.again].off:"");if(LAY&&LAY.T===T&&LAY.key===key)return LAY;const N={};let nx=0,x1=0,y1=0;
 const node=id=>{const m=T.M[id],q={m,s:[]};for(let i=0;i<2;i++){const s=m.s[i],c=s.w!==undefined&&br.includes(T.M[s.w].br)?node(s.w):null;q.s.push(c?{x:c.x,y:c.y,c:s.w}:{x:m.br==="F"?q.s[0].x+2:nx++,y:m.rd*RH,c:-1})}
  q.x=(q.s[0].x+q.s[1].x)/2;q.y=(m.rd+1)*RH;N[id]=q;x1=Math.max(x1,q.s[1].x);y1=Math.max(y1,q.y);return q};
 if(br[0]==="W"){const f=node(T.last);if(T.again!==undefined&&!T.M[T.again].off){const m=T.M[T.again];N[m.id]={m,s:f.s.map(s=>({x:s.x,y:f.y,c:-1})),x:f.x,y:f.y+RH};f.up=0;y1=f.y+RH}
   const t=T.M.find(m=>m.br==="T");if(t){nx=x1+1;const q=node(t.id);q.y=(t.rd+1)*RH}}else{const l=T.M.filter(m=>m.br==="L").pop();node(l.id)}
 return LAY={T,key,N,w:x1,h:y1+RH*.6}}
const climbed=t=>{const n=Math.floor(t/6),r=t-n*6;return 3*n*(n-1)+n*(r+1)};           // vanilla: a sixth of the frames so far, each frame
const HIT=[30,-20,15,-12,10,-8,6,-4,2,1];                                              // vanilla's shake as they stop (lbl_803B7C80)
// one entrant's head on their match's line: at its foot, climbing, at the bar, gone on to the middle, or back down
function headAt(q,i){const m=q.m,s=q.s[i],H=q.y-s.y;let x=s.x*SX,y=s.y,dx=0;if(m.at!==undefined&&TN.tk>=m.at){const t=TN.tk-m.at,c=climbed(t);if(c<H)y=s.y+c;else{let k=0;while(climbed(k)<H)k++;y=q.y;const h=t-k;if(h<10)y+=HIT[h]*.1}}
 if(m.dt!==undefined){const t=TN.tk-m.dt;if(m.win===i){const D=q.x*SX-x;x+=Math.sign(D)*Math.min(Math.abs(D),t*2*Math.max(1,Math.abs(D)/90));y=q.y}else y=Math.max(s.y,q.y-t*2)}return[x,y]}
const arrived=q=>q.m.dt===undefined||(d=>(TN.tk-q.m.dt)*2*Math.max(1,d/90)>=d)(Math.abs(q.s[Math.max(0,q.m.win)].x-q.x)*SX);
const YEL=[1,1,0,1],RED=[1,0,0,1];
const fromText=(m,i)=>{const s=m.s[i],T=TN.T;return s.w!==undefined?"Winner of "+T.M[s.w].no:s.l!==undefined?"Loser of "+T.M[s.l].no:""};
const PO=[320,186];
function tree(p){const T=TN.T,Y=layout(T,p.br),N=Y.N;if(!N[TN.sel])TN.sel=firstOf(Object.values(N).map(q=>q.m));const S=N[TN.sel],fit=Math.max(.19,Math.min(1,(VX1-VX0-50)/(Y.w*SX+40),(VY1-VY0-20)/(Y.h+46))),z1=TN.Z?1:fit;
 // the view: the whole of it, or close to the chosen match, never past its edges
 const hw=(VX1-VX0)/2/z1,hh=(VY1-VY0)/2/z1,cl=(v,a,b)=>a>b?(a+b)/2:Math.max(a,Math.min(b,v)),tx=cl(S.x*SX,-44+hw,Y.w*SX+44-hw),ty=cl(S.y-18,-46+hh,Y.h+8-hh);
 if(!TN.cam||TN.cam.k!==Y.key+p.w){TN.cam={k:Y.key+p.w,x:tx,y:ty,z:z1}}else if(TN.camT!==TN.tk){const C=TN.cam,n=Math.max(1,TN.tk-TN.camT);for(const[k,v,m]of[["x",tx,1],["y",ty,1],["z",z1,.004]]){const d=v-C[k],st=(Math.abs(d)/7+m)*Math.min(n,4);C[k]=Math.abs(d)<=st?v:C[k]+Math.sign(d)*st}}TN.camT=TN.tk;
 const C=TN.cam,z=C.z,X=x=>PO[0]+(x-C.x)*z,YY=y=>PO[1]-(y-C.y)*z,w=Math.max(1.6,4.5*z),yl=[],rd=[];clipBox(VX0,VY0,VX1,VY1);
 const V=(l,x,a,b)=>l.push([X(x)-w/2,YY(Math.max(a,b))-w/2,X(x)+w/2,YY(Math.min(a,b))]),H=(l,a,b,y)=>l.push([X(Math.min(a,b))-w/2,YY(y)-w/2,X(Math.max(a,b))+w/2,YY(y)+w/2]);
 for(const q of Object.values(N)){const m=q.m,cx=q.x*SX,on=m.win>=0&&m.dt!==undefined&&arrived(q),top=!Object.values(N).some(o=>o.s.some(s=>s.c===m.id))&&!(m.br==="F"&&T.again!==undefined&&!T.M[T.again].off);
  q.s.forEach((s,i)=>{V(yl,s.x*SX,s.y,q.y);if(on&&m.win===i){V(rd,s.x*SX,s.y,q.y);H(rd,s.x*SX,cx,q.y)}});H(yl,q.s[0].x*SX,q.s[1].x*SX,q.y);if(top){V(yl,cx,q.y,q.y+RH*.5);if(on)V(rd,cx,q.y,q.y+RH*.5)}q.top=top}
 rects(-1,yl,YEL);rects(-1,rd,RED);
 const big=z>.72,hs=Math.max(13,27*z),lab=(s,x,y,a,col,bw)=>{const W=Math.min(bw,SIS.width(s,{sc:[a,a*1.16]}));rects(-1,[[x-W/2-2,y-6.5,x+W/2+2,y+6.5]],[0,0,0,.8]);TC(s,x-bw/2,y,a,a*1.16,{bw,al:1,fit:1,col})};
 for(const q of Object.values(N)){const m=q.m,cx=X(q.x*SX),cy=YY(q.y);
  if(big&&(m.win<0||m.dq&&arrived(q))){const pl_=m.at!==undefined&&TN.tk>=m.at&&m.win<0,s=m.dq?"Didn't play":pl_?m.sc.join(" - "):m.room?"Room "+m.room:String(m.no);lab(s,cx,cy+(m.dq||pl_?-14:14),pl_?.5:.38,pl_?RGB.w:m.room?RGB.green:RGB.grey,70)}
  if(big&&m.win>=0&&!m.dq&&!m.auto&&arrived(q)&&m.sc[0]+m.sc[1]>0)q.s.forEach((s,i)=>{const sx=X(s.x*SX);lab(String(m.sc[i]),sx+(i?-15:15),cy-11,.4,m.win===i?[1,.45,.4,1]:RGB.grey,16)});
  q.s.forEach((s,i)=>{const e=m.e[i];if(e<0){if(big&&s.c<0)lab(fromText(m,i),X(s.x*SX),YY(s.y)+7,.32,RGB.grey,62);return}
   if(s.c>=0&&!arrived(N[s.c]))return;if(m.win===i&&arrived(q)&&!q.top)return;const o=pl(nameOf(e))||{c:-1,k:0};let[x,y]=headAt(q,i);x=X(x);y=YY(y);if(m.win===i&&arrived(q)&&q.top)y=YY(q.y+RH*.5);
   stock(o.c,o.k,x-hs/2,y,hs);if(big)lab(nm(nameOf(e)),x,y+20,.38,nameOf(e)===ME?RGB.gold:isAI(e)?[.72,.78,.95,1]:RGB.w,62)})}
 clipBox();if(G.scr==="champ")return;const sy=YY(S.y),q=[X(S.s[0].x*SX)-hs*.8,X(S.s[1].x*SX)+hs*.8],a=Math.max(VX0+2,q[0]),b=Math.min(VX1-2,q[1]),t=Math.max(VY0+2,sy-hs*.75),u=Math.min(VY1-2,Math.max(t+20,YY(Math.min(S.s[0].y,S.s[1].y))+(big?30:hs*.7)));if(u>t&&b>a)cursor((wx(a)+wx(b))/2,(wy(t)+wy(u))/2,(b-a)*PX,(u-t)*PX)}
const firstOf=l=>{const c=l.filter(m=>!m.bye&&!m.off),me_=c.find(m=>TOUR.ready(m)&&m.e.includes(me()));return(me_||c.find(TOUR.ready)||c[c.length-1]||l[0]).id};
// a page of standings: a pool, a round robin, a Swiss tournament; a round's matches beside it
const roundM=p=>TN.T.M.filter(m=>m.br==="P"&&(p.g<0||m.g===p.g)&&m.rd===TN.rd);
const lastRd=p=>Math.max(0,...TN.T.M.filter(m=>m.br==="P"&&(p.g<0||m.g===p.g)).map(m=>m.rd));
function tableOf(p){const T=TN.T,R=TOUR.table(T,p.g),sw=T.o.fmt===3,n=12,go_=T.o.fmt===4?T.o.adv:0;TN.rd=Math.min(TN.rd,lastRd(p));const M=roundM(p);if(!M.some(m=>m.id===TN.sel))TN.sel=firstOf(M);
 if(win(54,50,322,VY1,p.t,R.length+" players")){[["W - L",218,44],["Games",262,s_=50]].forEach(([s,x,w])=>TC(s,x,82,.32,.37,{bw:w,al:1,col:RGB.grey}));const my=R.findIndex(q=>q.e===me()),top=Math.max(0,Math.min(R.length-n,(TN.tt||0)));TN.tt=top;
  R.slice(top,top+n).forEach((q,i)=>{const y=97+i*17.3,k=top+i,o=pl(nameOf(q.e))||{c:-1,k:0},out=T.out.has(q.e);rects(-1,[[62,y-8,314,y+8]],go_&&k<go_?[.05,.16,.05,.85]:[0,0,0,.72]);TC(String(k+1),64,y,.4,.46,{bw:22,al:1,col:k===0?RGB.gold:RGB.grey});stock(o.c,o.k,90,y,15,out?.4:1);TC(nm(nameOf(q.e)),110,y,.42,.48,{bw:104,fit:1,col:out?RGB.dim:q.e===me()?RGB.gold:isAI(q.e)?[.72,.78,.95,1]:RGB.w});
   TC(q.w+" - "+q.l,218,y,.42,.48,{bw:44,al:1});TC(out?"Left":q.gw+" - "+q.gl,264,y,.38,.44,{bw:48,al:1,fit:1,col:RGB.grey})});more(66,313,top,R.length-top-n);if(R.length<=n&&go_)TC("Green: goes on to the bracket",66,313,.32,.36,{col:RGB.green});else if(R.length<=n&&sw)TC("Level: whose opponents won more is ahead",66,313,.32,.36,{col:RGB.grey})}
 const tot=T.o.fmt===3?T.rounds:lastRd(p)+1;if(win(328,50,586,VY1,"ROUND "+(TN.rd+1)+" OF "+tot,"")){const at=M.findIndex(m=>m.id===TN.sel),v=7,t=Math.max(0,Math.min(M.length-v,at-3));M.slice(t,t+v).forEach((m,i)=>{const y=93+i*32.5,pl_=m.at!==undefined&&TN.tk>=m.at&&m.win<0;rects(-1,[[336,y-14,578,y+14]],[0,0,0,.72]);
   [0,1].forEach(k=>{const e=m.e[k],o=e>=0&&pl(nameOf(e)),X=k?560:338,L_=m.win>=0&&m.win!==k;if(o){stock(o.c,o.k,X,y,16,L_?.45:1);TC(nm(nameOf(e)),k?478:358,y,.4,.46,{bw:78,al:k?2:0,fit:1,col:L_?RGB.dim:nameOf(e)===ME?RGB.gold:RGB.w})}else TC("Free round",470,y,.36,.42,{bw:104,al:2,col:RGB.grey})});
   if(!m.bye)TC(m.win>=0?m.dq?"Left":m.auto?m.win?"0 - 1":"1 - 0":m.sc.join(" - "):pl_?m.sc.join(" - "):m.room?"Room "+m.room:"Next",436,y,.4,.46,{bw:42,al:1,fit:1,col:m.win>=0?RGB.w:pl_||m.room?RGB.green:RGB.grey});if(m.id===TN.sel)cursor((wx(336)+wx(578))/2,wy(y),242*PX,28*PX)});more(334,313,t,M.length-t-v);
  if(TN.rd>0)arrows(334,900,62,0,0);}}
let s_;
function info(){const T=TN.T,m=T.M[TN.sel];if(!m||!win(54,328,586,409,m.bye?"FREE ROUND":"MATCH "+m.no,""))return;TC(TOUR.roundName(T,m)+", "+SETN[setOf(m)].toLowerCase(),160,340,.38,.44,{bw:416,al:2,fit:1,col:RGB.grey});
 const side=(i,x0,al)=>{const e=m.e[i],q=e>=0&&pl(nameOf(e)),L_=m.win>=0&&m.win!==i;if(q){face(q,al?x0+142:x0+24,380,.5,false,L_?{tint:[.4,.4,.42,1]}:undefined);TC(nm(q.n),al?x0:x0+48,374,.52,.58,{bw:118,al:al?2:0,fit:1,col:L_?RGB.dim:q.n===ME?RGB.gold:RGB.w});TC(isAI(e)?TN.like[e]:L_?"":m.win>=0?"Won":"",al?x0:x0+48,391,.36,.42,{bw:118,al:al?2:0,fit:1,col:RGB.gold})}else if(!m.bye)TC(fromText(m,i),x0+6,380,.44,.5,{bw:154,al:al?2:0,fit:1,col:RGB.grey})};side(0,62,0);side(1,412,1);
 const p=m.at!==undefined&&TN.tk>=m.at&&m.win<0,s=m.bye?"Nobody to play":m.win>=0?m.dq?"Not played":m.auto?"Decided":m.sc.join(" - "):p?m.sc.join(" - "):m.room?"Room "+m.room:TOUR.ready(m)?"Waits for a room":"Not yet";TC(s,234,373,m.win>=0||p?.8:.5,m.win>=0||p?.86:.56,{bw:172,al:1,fit:1});TC(m.win>=0||m.bye?"":p?"Room "+m.room+", playing":m.room?m.e.includes(me())&&m.left?"Starts in "+clock(m.left):"They are on their way":"",234,394,.36,.42,{bw:172,al:1,fit:1,col:RGB.green})}
function bracket(){const p=page();if(p.k==="tree"){rects(D.w[p.w],titleRect(),[1,1,1,1],{rgb:1});tree(p)}else tableOf(p);info();const P=pages();if(P.length>1){TC(p.k==="tree"?"L / R: "+(P[(TN.pg+1)%P.length].w||P[(TN.pg+1)%P.length].t||"").toLowerCase():"L / R: next pool",430,40,.34,.4,{bw:150,al:2,col:RGB.gold})}
 if(TN.note)TC(TN.note,0,0,.4,.4,{})}
// ---- places, now or at the end
MW.places=m=>{const T=TN.T,P=TOUR.places(T),out=new Set(P.map(p=>p.e)),n=T.n,rest=[...Array(n).keys()].filter(e=>!out.has(e)),A=[...rest.map(e=>({e,p:0})),...P],two=n>16;if(modal(two?60:170,60,two?580:470,409,T.over?"FINAL PLACES":"PLACES SO FAR",n+" players")){m.n=Math.max(0,Math.ceil((A.length-32)/16));m.top=Math.min(m.top,m.n);if(m.n)more(74,400.5,m.top*16,A.length-m.top*16-32);A.slice(m.top*16,m.top*16+32).forEach((q,i)=>{const c=Math.floor(i/16),x=(two?70:184)+c*255,W=two?245:272,y=93+(i%16)*19.4,o=pl(nameOf(q.e))||{c:-1,k:0};rects(-1,[[x,y-9,x+W,y+9]],q.p===1?[.3,.22,.03,.9]:[0,0,0,.72]);
  TC(q.p?String(q.p):"-",x+2,y,.44,.5,{bw:28,al:1,col:q.p===1?RGB.gold:q.p?RGB.w:RGB.grey});stock(o.c,o.k,x+34,y,16);TC(nm(nameOf(q.e)),x+56,y,.44,.5,{bw:106,fit:1,col:nameOf(q.e)===ME?RGB.gold:RGB.w});TC(T.out.has(q.e)?"Left":q.p?"":"Still in",x+166,y,.36,.42,{bw:W-174,al:2,col:RGB.grey})})}return["Places.",[...(m.n?[["Up / Down","More"]]:[]),["B","Back"]]]};
MW.match=m=>{const q=TN.T.M[m.id],h=112+m.o.length*27;const y=Math.max(56,226-h/2);if(modal(170,y,470,y+h,"MATCH "+q.no,TOUR.roundName(TN.T,q))){duo(q,182,458,y+54,.66);rows(190,450,y+108,27,.76,m.o.map(o=>({n:o[0],g:o[2]})),m.cur,0,9)}return["This match.",[["A","Choose"],["B","Back"]]]};
function openMatch(){const T=TN.T,m=T.M[TN.sel];if(!m||m.bye)return;const o=[],a=m.e.map(e=>e<0?"":nm(nameOf(e)));
 if(TOUR.ready(m)&&m.e.includes(me())&&m.room&&!TN.res)o.push(["Go to the match",()=>goMatch(m),1]);else if(m.room&&m.win<0)o.push(["Watch",()=>{note("The spectating window opens over the lobby.")},1]);
 if(G.host){if(TOUR.ready(m)&&!TN.res)[0,1].forEach(i=>o.push([a[i]+(m.e[i]===me()?" win":" wins")+" the set",()=>{const n=NEED[setOf(m)],s=[0,0];s[i]=n;m.at=m.at===undefined?TN.tk-60:Math.min(m.at,TN.tk);done(m,i,s)}]));if(TOUR.canUndo(T,m.id))o.push(["Play it again",()=>{const k=TOUR.after(T,m.id).filter(i=>T.M[i].win>=0).length;G.box={kind:"ask",h:k?"This also undoes "+k+(k>1?" others.":" other."):"Undo this result?",sel:1,yes:()=>{TOUR.undo(T,m.id);T.M.forEach(x=>{if(x.win<0&&x.room&&(x.id===m.id||!TOUR.ready(x))){L.rooms=L.rooms.filter(r=>r.tn!==x.id);x.room=0;x.gm=undefined;x.at=undefined}x.auto=x.win<0?0:x.auto});TN.over=0;fresh();TN.called=-1}}}]);
  m.e.forEach((e,i)=>{if(e>=0&&!T.out.has(e)&&!T.over)o.push([a[i]+(e===me()?" leave":" leaves"),()=>{G.box={kind:"ask",h:a[i]+(e===me()?" leave":" leaves")+" for good?",sel:1,yes:()=>{TOUR.leave(T,e);T.M.forEach(x=>{if(x.win>=0&&x.room)L.rooms.forEach(r=>{if(r.tn===x.id&&r.gone===undefined)r.gone=TN.tk+60})});fresh()}}}])})}
 if(!o.length){note(m.win>=0?"This match is over.":TOUR.ready(m)?"This match waits for a free room.":"Its players aren't known yet.");return}open("match",{id:m.id,o,cur:0})}
function matchRoom(r){const m=TN.T.M[r.tn];if(m.win<0&&m.e.includes(me()))goMatch(m);else note("Only its two players go in. Y watches it.")}
// ---- the champion: vanilla's, over the finished bracket (GmTou3p model 0, third animation); joint 1 carries the emblem
function champ(){const P=pages();TN.pg=P.findIndex(p=>p.br&&p.br[0]==="W");if(TN.pg<0){TN.pg=0;TN.Z=0;tableOf(page());rects(-1,[[47,47,593,413]],[0,0,.02,.72])}else{TN.Z=0;tree(page())}
 const e=TOUR.champion(TN.T),q=pl(nameOf(e))||{c:2,k:0},t=G.t-12;if(t<0)return;const f=Math.min(110,t),M=D.scenes.champ.models[0],X=HSD.pose(M,{f}).X[1],s=Math.hypot(X[0],X[1],X[2]);emblem(q.c,wxInv(X[12]),wY(X[13]+5),s*1.05,[1,.6,.12,.42]);HSD.setFog(false);HSD.draw(M,{f,t:[0,5,0]});HSD.setFog(true);if(t>84){TC(nm(nameOf(e)),248,252,.82*Math.min(1,(t-84)/14),.95,{bw:144,al:1,fit:1})}}
// ---------------------------------------------------------------- the buttons
const tHints=()=>{const s=G.scr;if(s==="champ")return G.t>125?[["A","Final places"]]:[["A","Skip"]];if(s==="entr"){if(TN.mv>=0)return[["A","Put here"],["B","Put back"]];const h=[];if(TN.f==="btn"){if(BTN().length)h.push(["A","Select"])}else if(G.host)h.push(["A","Choose"]);if(TN.f==="list"&&G.host&&TS.sd)h.push(["X","Move"]);if(G.host&&!(TN.T&&TN.T.over))h.push(["START","Start"]);h.push(["B","Lobby"]);return h}
 const p=page(),h=[["A","Match"],["X","Places"]];if(p.k==="tree")h.push(["Y",TN.Z?"Whole view":"Closer"]);if(TN.T.over)h.push(["START","Champion"]);h.push(["B","Lobby"]);return h};
function near(dir){const p=page(),N=layout(TN.T,p.br).N,S=N[TN.sel],all=Object.values(N);if(!S)return;let t=null;
 if(dir==="up"){t=all.find(q=>q.s.some(s=>s.c===TN.sel))||(S.m.br==="F"&&all.find(q=>q.m.br==="R"));}
 else if(dir==="down"){t=S.m.br==="R"?all.find(q=>q.m.br==="F"):S.s.map(s=>N[s.c]).filter(Boolean).sort((a,b)=>b.y-a.y)[0]}
 else{const d=dir==="right"?1:-1;t=all.filter(q=>(q.x-S.x)*d>.01).sort((a,b)=>Math.abs(a.y-S.y)*3/RH+Math.abs(a.x-S.x)-Math.abs(b.y-S.y)*3/RH-Math.abs(b.x-S.x))[0]}if(t)TN.sel=t.m.id}
function tPress(b){const s=G.scr;if(s==="champ"){if(b==="a"||b==="start"||b==="b"){if(G.t<125)G.t=125;else{TN.Z=0;go("brk");open("places")}}return}
 if(s==="entr"){const E=TN.E,B=BTN();G.pul=10;if(TN.mv>=0){const n=inIt().length,d=b==="up"?-1:b==="down"?1:0,j=TN.mv+d;if(d&&j>=0&&j<n){[E[TN.mv],E[j]]=[E[j],E[TN.mv]];TN.mv=TN.c=j}else if(b==="a"||b==="x"||b==="start")TN.mv=-1;else if(b==="b"){const e=E.splice(TN.mv,1)[0];E.splice(TN.m0,0,e);TN.c=TN.m0;TN.mv=-1}return}
  if(b==="b")return enter();if(b==="start"&&G.host&&!(TN.T&&TN.T.over))return start();
  if(TN.f==="btn"){if(b==="up")TN.b=Math.max(0,TN.b-1);else if(b==="down")TN.b=Math.min(B.length-1,TN.b+1);else if(b==="left"&&E.length)TN.f="list";else if(b==="a"&&B.length)({"Start the tournament":start,"Add a Phillip":()=>{if(inIt().length>=64)note("64 players at most.");else open("phil",{d:{c:2,k:0,pre:0,n:1,at:-1},cur:0})},"Mix the order":()=>{const i=inIt();shuffle(i);TN.E=[...i,...E.filter(e=>e.sit)];note("New order.")},"Take everyone in":()=>{E.forEach(e=>e.sit=0);note("Everyone plays.")},"Settings":()=>open("tset",{cur:1}),"See the results":()=>{TN.Z=0;go("brk")},"New tournament":()=>{TN.T=null;L.rooms=JSON.parse(L0)[1].map(r=>(r.p=r.p.map(n=>n&&L.players.some(p=>p.n===n)?n:0),r.q=(r.q||[]).filter(n=>L.players.some(p=>p.n===n)),r)).filter(r=>r.p.some(n=>n));TN.b=0},"Enter":()=>{E.find(e=>e.n===ME).sit=0},"Leave it":()=>{E.find(e=>e.n===ME).sit=1}})[B[TN.b]]();return}
  if(b==="up")TN.c=Math.max(0,TN.c-1);else if(b==="down")TN.c=Math.min(E.length-1,TN.c+1);else if(b==="right"&&B.length)TN.f="btn";else if(b==="x"&&G.host&&TS.sd&&E[TN.c]&&!E[TN.c].sit){TN.mv=TN.m0=TN.c}
  else if(b==="a"&&E[TN.c]&&G.host&&!(TN.T&&TN.T.over)){const e=E[TN.c],o=[];if(TS.sd&&!e.sit)o.push("Move");if(e.ai)o.push("Change","Take out");else o.push(e.sit?"Let them play":e.n===ME?"Sit out":"Sits out");open("entrant",{n:e.n,e,o,y:121+(TN.c-TN.top)*20.3})}return}
 const p=page();if(b==="b"){enter();return}if(b==="x")return open("places");if(b==="start"&&TN.T.over){TN.sel=TN.T.last===undefined?TN.sel:TN.T.last;go("champ");return}if(b==="y"&&p.k==="tree"){TN.Z^=1;return}
 if(b==="l"||b==="r"){const n=pages().length;if(n>1){TN.pg=(TN.pg+(b==="r"?1:n-1))%n;TN.cam=0;G.win=0}return}if(b==="a")return openMatch();
 if(p.k==="tree"){if(["up","down","left","right"].includes(b))near(b)}else{const M=roundM(p),i=M.findIndex(m=>m.id===TN.sel);if(b==="down"){if(i<M.length-1)TN.sel=M[i+1].id;else TN.tt=(TN.tt||0)+1}else if(b==="up"){if(i>0)TN.sel=M[i-1].id;else TN.tt=Math.max(0,(TN.tt||0)-1)}else if(b==="left"&&TN.rd>0){TN.rd--;TN.sel=-1}else if(b==="right"&&TN.rd<lastRd(p)){TN.rd++;TN.sel=-1}}}
const pressT=pressModal;pressModal=function(b){const m=top_(),ud=b==="up"?-1:b==="down"?1:0,lr=b==="left"?-1:b==="right"?1:0;if(!m||!["tset","entrant","phil","called","places","match"].includes(m.k))return pressT(b);if(m.t<9)return;if(lr){if(lr>0)G.ar=5;else G.al=5}
 const mv=N=>{if(ud){m.cur=(m.cur+ud+N)%N;G.pul=10}};
 if(m.k==="tset"){let R=shown();const N=R.length;if(ud){do m.cur=(m.cur+ud+N)%N;while(R[m.cur][0]==="h");G.pul=10}const[k,,o0]=R[m.cur],o=o0&&opts(o0);if(lr&&o){TS[k]=typeof o[0]==="number"?step(TS[k],lr,o[0],o[1]):step(TS[k],lr,0,o.length-1);if(TS.adv>=TS.pool)TS[k==="adv"?"pool":"adv"]=k==="adv"?TS.adv+1:TS.pool-1;if(k==="ent")TN.E=TN.E.filter(e=>e.ai);sync2()}
  if(b==="x"){Object.assign(TS,TS0);sync2();note("Back to the defaults.")}else if(b==="b"||b==="start")close();else if(b==="a"){if(k==="ok")close();else if(k==="ai")open("phil",{d:{c:2,k:0,pre:0,n:1,at:-1},cur:0});else{do m.cur=(m.cur+1)%N;while(R[m.cur][0]==="h");G.pul=10}}}
 else if(m.k==="entrant"){mv(m.o.length);if(b==="b")close();else if(b==="a"){const w=m.o[m.cur],e=m.e;close();if(w==="Move"){TN.mv=TN.m0=TN.E.indexOf(e)}else if(w==="Change")open("phil",{d:{c:e.c,k:e.k,pre:e.pre,n:1,at:TN.E.indexOf(e)},cur:0});else if(w==="Take out"){if(e.fill)note("Fill with Phillips put him here.");else TN.E=TN.E.filter(x=>x!==e)}else e.sit=e.sit?0:1;sync2()}}
 else if(m.k==="phil"){const d=m.d,N=aiRows(d).length,last=N-1;mv(N);if(lr){if(m.cur===1)d.k=step(d.k,lr,0,CK[d.c]-1);if(m.cur===2)d.pre=step(d.pre,lr,0,LIKES.length-1);if(m.cur===3&&d.at<0)d.n=step(d.n,lr,1,Math.max(1,Math.min(8,64-inIt().length)))}
  if(b==="b")close();else if(b==="a"&&m.cur===0)open("chars",{d,g:{ai:1,ctl:4},cur:Math.max(0,GRID.indexOf(d.c)),ph:1});else if(b==="start"||b==="a"&&m.cur===last){if(d.at>=0){const e=TN.E[d.at];e.c=d.c;e.k=d.k;e.pre=d.pre;e.fill=0}else for(let i=0;i<d.n;i++)addAI(d);sync2();close();note(d.at>=0?"Changed.":d.n>1?d.n+" Phillips are in.":"Phillip is in.")}else if(b==="a"){m.cur++;G.pul=10}}
 else if(m.k==="called"){mv(2);if(b==="b"||b==="a"&&m.cur===1)close();else if(b==="a"||b==="start"){const q=TN.T.M[m.id];close();if(q.win<0)goMatch(q)}}
 else if(m.k==="places"){if(ud)m.top=Math.max(0,Math.min(m.n||0,m.top+ud));if(b==="b"||b==="a"||b==="x")close()}
 else if(m.k==="match"){mv(m.o.length);if(b==="b")close();else if(b==="a"){const f=m.o[m.cur][1];close();f()}}};
// a Phillip always has a character: "No default" isn't for him
const charsPress=pressModal;pressModal=function(b){const m=top_();if(m&&m.k==="chars"&&m.ph){const c=m.d.c,k=m.d.k;charsPress(b);if(m.d.c<0){m.d.c=c<0?2:c;m.d.k=k;if(!G.ms.includes(m)){note("Phillip needs a character.");open("chars",{d:m.d,g:m.g,cur:m.cur,ph:1})}}return}charsPress(b)};
// somebody who leaves the lobby leaves the tournament too: their matches go to the others, their name stays on the bracket
const dropT=drop;drop=function(n){const e=TN.T&&!TN.T.over?TN.who.indexOf(n):-1,q=pl(n);if(e>=0&&q&&!q.ai)AI.push(Object.assign({},q));dropT(n);if(e>=0){TOUR.leave(TN.T,e);fresh()}};
const tickT=tick;tick=function(){tickT();if(TN.on){if(TN.T)runMatches();else TN.tk++;resTick();battleTick();if(TN.T&&TN.over&&!TN.shown&&TN.tk-TN.ot>150&&(G.scr==="brk"||G.scr==="lobby")&&!G.ms.length&&!G.box&&settled()){TN.shown=1;if(TN.T.last!==undefined)TN.sel=TN.T.last;go("champ")}if(!TN.over)TN.shown=0}};
TN.dw=0;
// the match itself is the game's: the mockup asks how it went
const drawT=draw;draw=function(){drawT();if(G.box&&G.box.play){rects(-1,[[150,150,490,330]],[.02,.02,.05,.95]);nineT(S4.models[12][15].d[0].tex[0].im,150,150,490,330,7,.6,[.62,.62,.66,1]);TC("The set is played in the game here.",160,176,.46,.52,{bw:320,al:1,fit:1});TC("Did you win it?",160,204,.6,.66,{bw:320,al:1,col:RGB.gold});rows(210,430,248,34,.9,[{n:"I won"},{n:"I lost"}],G.box.sel,0,2)}};
const pressB=press;press=function(b,ch){const X=G.box;if(X&&X.play){if(b==="up"||b==="down")X.sel^=1;else if(b==="a"){G.box=null;X.sel?X.no():X.yes()}return}pressB(b,ch)};
// the lobby's own rooms leave the line of play alone: a tournament's room has no waiting line and nobody swaps in it
