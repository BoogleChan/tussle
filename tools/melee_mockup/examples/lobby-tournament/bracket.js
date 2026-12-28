"use strict";
// A tournament's rules, with nothing drawn: who plays whom, in every format. Written to be carried over to the lobby's own code
// (lobby_state / lobby_authority) as it is. Entrants are numbers, in seed order (0 = first seed).
//
// A match: {id, br, rd, no, s:[src,src], e:[a,b], win:-1|0|1, sc:[games,games], g pool, bye, dq}
//   br  "W" winners (or the only bracket)  "L" losers  "F" final of a double elimination  "R" the final played again
//       "T" third place  "P" a round robin's or a Swiss round's match
//   src {e} an entrant, {w} the winner of a match, {l} its loser, {k:[final, side]} the same two again
const TOUR=(()=>{
const order=n=>{let o=[0];while(o.length<n){const l=o.length*2;o=o.flatMap(x=>[x,l-1-x])}return o};
function make(T,br,rd,a,b,g){if(!a||!b)return a||b||null;const m={id:T.M.length,br,rd,s:[a,b],e:[-1,-1],win:-1,sc:[0,0],g:g===undefined?-1:g};T.M.push(m);return{w:m.id}}
const loser=q=>q&&q.w!==undefined?{l:q.w}:null;
// a bracket of the entrants in `list` (seed order). An empty place is a bye: that match is never made
function elim(T,list,o){let N=2;while(N<list.length)N*=2;let cur=order(N).map(i=>i<list.length?{e:list[i]}:null),rd=0;const lost=[];
 while(cur.length>1){const nx=[],ls=[];for(let i=0;i<cur.length;i+=2){const real=cur[i]&&cur[i+1],q=make(T,"W",rd,cur[i],cur[i+1]);nx.push(q);ls.push(real?loser(q):null)}lost.push(ls);cur=nx;rd++}
 const top=cur[0];T.wr=rd;if(!o.dbl){if(o.third&&list.length>3){const f=T.M[top.w];make(T,"T",rd-1,{l:f.s[0].w},{l:f.s[1].w})}T.last=top.w;return}
 // the losers' side: its own round, then one against those who just lost above, crossed over so rematches come late
 let L=lost[0],lr=0;for(let r=1;r<=lost.length;r++){if(L.length>1){const nx=[];let made=0;for(let i=0;i<L.length;i+=2){made|=!!(L[i]&&L[i+1]);nx.push(make(T,"L",lr,L[i],L[i+1]))}L=nx;if(made)lr++}
  if(r<lost.length){let d=lost[r].slice();if(r%2)d.reverse();else if(d.length>1){const h=d.length/2;d=d.slice(h).concat(d.slice(0,h))}let made=0;L=L.map((q,i)=>{made|=!!(q&&d[i]);return make(T,"L",lr,q,d[i])});if(made)lr++}}
 T.lr=lr;const f=make(T,"F",rd,top,L[0]);T.last=f.w;if(o.reset){const m={id:T.M.length,br:"R",rd:rd+1,s:[{k:[f.w,0]},{k:[f.w,1]}],e:[-1,-1],win:-1,sc:[0,0],g:-1,off:1};T.M.push(m);T.again=m.id}}
// everyone against everyone: the circle method, one round at a time
function robin(T,list,g,twice){const a=list.slice();if(a.length%2)a.push(-1);const n=a.length,R=n-1;for(let t=0;t<(twice?2:1);t++){const c=a.slice();for(let r=0;r<R;r++){for(let i=0;i<n/2;i++){let x=c[i],y=c[n-1-i];if(x<0||y<0)continue;if((r+(i?i:0)+t)%2)[x,y]=[y,x];make(T,"P",r+t*R,{e:x},{e:y},g)}c.splice(1,0,c.pop())}}T.rounds=Math.max(T.rounds||0,R*(twice?2:1))}
const met=(T,a,b)=>T.M.some(m=>m.br==="P"&&m.e.includes(a)&&m.e.includes(b));
// the next Swiss round: those with the same score meet, nobody twice while that can be helped, the lowest without one gets the bye
function swiss(T){const S=table(T,-1).filter(q=>!T.out.has(q.e)).map(q=>q.e),rd=T.made;if(S.length<2)return false;const had=e=>T.M.some(m=>m.bye&&m.e[0]===e);
 if(rd===0)S.sort((a,b)=>a-b);
 let bye=-1;if(S.length%2){let i=S.length-1;while(i>0&&had(S[i]))i--;if(had(S[i]))i=S.length-1;bye=S.splice(i,1)[0]}
 let P=null,tries=0;if(rd===0){const h=S.length/2;P=[];for(let i=0;i<h;i++)P.push([S[i],S[i+h]])}
 else{const go=(l,p)=>{if(!l.length)return p;if(++tries>20000)return null;for(let i=1;i<l.length;i++){if(met(T,l[0],l[i]))continue;const q=go(l.filter((_,k)=>k&&k!==i),[...p,[l[0],l[i]]]);if(q)return q}return null};P=go(S,[]);if(!P){P=[];for(let i=0;i<S.length;i+=2)P.push([S[i],S[i+1]])}}
 for(const[a,b]of P)make(T,"P",rd,{e:a},{e:b});if(bye>=0)T.M.push({id:T.M.length,br:"P",rd,s:[{e:bye},{e:-1}],e:[bye,-1],win:0,sc:[0,0],g:-1,bye:1});T.made++;return true}
// o: {fmt 0 single 1 double 2 round robin 3 swiss 4 pools, third, reset, rounds (0 = by itself), twice, pool, adv, dbl}
function create(n,o){const T={n,o,M:[],out:new Set(),made:0,rounds:0,over:false,stage:0};const all=[...Array(n).keys()];
 if(o.fmt<2)elim(T,all,{dbl:o.fmt===1,third:o.third,reset:o.reset});
 else if(o.fmt===2){T.pools=[all];robin(T,all,0,o.twice)}
 else if(o.fmt===3){T.rounds=o.rounds||Math.max(1,Math.ceil(Math.log2(n)));T.rounds=Math.min(T.rounds,n-1+(n%2));swiss(T)}
 else{const k=Math.max(2,Math.ceil(n/o.pool));T.pools=Array.from({length:k},()=>[]);all.forEach(i=>{const r=Math.floor(i/k),c=i%k;T.pools[r%2?k-1-c:c].push(i)});T.pools.forEach((p,g)=>robin(T,p,g))}
 settle(T);return T}
const ent=(T,q)=>{if(q.e!==undefined)return q.e;if(q.k)return T.M[q.k[0]].e[q.k[1]];const m=T.M[q.w!==undefined?q.w:q.l];if(m.win<0)return-1;return m.e[q.w!==undefined?m.win:1-m.win]};
const ready=m=>!m.off&&!m.bye&&m.win<0&&m.e[0]>=0&&m.e[1]>=0;
// carries results on: fills in who comes next, gives a player who left's matches away, makes the next round or the bracket
function settle(T){for(let go=1;go;){go=0;for(const m of T.M){if(m.br==="R"){const f=T.M[m.s[0].k[0]],on=f.win===1&&!T.out.has(f.e[0]);if(on===!!m.off){m.off=on?0:1;go=1}}
   if(m.bye)continue;for(let i=0;i<2;i++){const e=ent(T,m.s[i]);if(e!==m.e[i]){m.e[i]=e;go=1}}
   if(ready(m)){const a=T.out.has(m.e[0]),b=T.out.has(m.e[1]);if(a||b){m.win=a?1:0;m.dq=1;go=1}}}
  if(!go&&T.o.fmt===3&&T.M.every(m=>m.win>=0)&&T.made<T.rounds)go=swiss(T)?1:0;
  if(!go&&T.o.fmt===4&&!T.stage&&T.M.every(m=>m.win>=0)){const G=T.pools.map((p,g)=>table(T,g).slice(0,T.o.adv).map(q=>q.e)),L=[];
    for(let r=0;r<T.o.adv;r++){const row=G.map(q=>q[r]).filter(e=>e!==undefined);if(r%2)row.reverse();L.push(...row)}T.q=apart(T,L,G.length);T.stage=1;elim(T,T.q,{dbl:T.o.dbl,third:T.o.third,reset:T.o.reset});go=1}}
 T.over=T.M.every(m=>m.win>=0||m.off)&&!(T.o.fmt===3&&T.made<T.rounds&&T.n-T.out.size>1);number(T)}
// two from one pool don't meet in the bracket's first round while that can be helped: try the later places in other orders
function apart(T,L,k){const pool=e=>T.pools.findIndex(p=>p.includes(e)),bad=l=>{let N=2;while(N<l.length)N*=2;const o=order(N);let c=0;for(let i=0;i<N;i+=2)if(l[o[i]]!==undefined&&l[o[i+1]]!==undefined&&pool(l[o[i]])===pool(l[o[i+1]]))c++;return c};
 let best=L,b=bad(L);for(let s=1;s<k&&b;s++){const h=L.slice(0,k),t=L.slice(k),q=[...h,...t.slice(s),...t.slice(0,s)],c=bad(q);if(c<b){b=c;best=q}}return best}
// the numbers people call matches by: in the order they are played
function number(T){const w={W:0,L:1,P:0,T:2,F:3,R:4},k=m=>[m.br==="P"?0:1,m.br==="W"?m.rd*2:m.br==="L"?m.rd+1.5:m.br==="P"?m.rd:99,w[m.br],m.id];let n=0;T.M.filter(m=>!m.bye).sort((a,b)=>{const x=k(a),y=k(b);for(let i=0;i<4;i++)if(x[i]!==y[i])return x[i]-y[i];return 0}).forEach(m=>m.no=++n)}
function report(T,id,side,sc){const m=T.M[id];if(!ready(m))return false;m.win=side;if(sc)m.sc=sc.slice();settle(T);return true}
// what a result carried on into: putting one back puts those back too
function after(T,id){const r=[];const go=i=>T.M.forEach(m=>{if(m.s.some(q=>q.w===i||q.l===i||q.k&&q.k[0]===i)&&!r.includes(m.id)){r.push(m.id);go(m.id)}});go(id);return r}
function canUndo(T,id){const m=T.M[id];if(m.win<0||m.bye||m.dq)return false;if(m.br==="P"){if(T.o.fmt===3)return m.rd===T.made-1;if(T.o.fmt===4&&T.stage)return false}return true}
function undo(T,id){if(!canUndo(T,id))return false;for(const i of[id,...after(T,id)]){const m=T.M[i];m.win=-1;m.sc=[0,0];m.dq=0}settle(T);return true}
function leave(T,e){T.out.add(e);settle(T)}
// wins first; then the results between those level (a round robin) or how strong their opponents were (Swiss); then games
function table(T,g){const who=g<0?[...Array(T.n).keys()]:T.pools[g],R=who.map(e=>({e,w:0,l:0,gw:0,gl:0,bh:0,h:0})),of=e=>R.find(q=>q.e===e);
 for(const m of T.M){if(m.br!=="P"||m.win<0||g>=0&&m.g!==g)continue;const a=of(m.e[m.win]);a.w++;if(m.bye)continue;const b=of(m.e[1-m.win]);b.l++;a.gw+=m.sc[m.win];a.gl+=m.sc[1-m.win];b.gw+=m.sc[1-m.win];b.gl+=m.sc[m.win]}
 for(const m of T.M){if(m.br!=="P"||m.win<0||m.bye||g>=0&&m.g!==g)continue;const a=of(m.e[0]),b=of(m.e[1]);a.bh+=b.w;b.bh+=a.w;if(a.w===b.w)of(m.e[m.win]).h++}
 const sw=T.o.fmt===3;R.sort((a,b)=>T.out.has(a.e)-T.out.has(b.e)||b.w-a.w||a.l-b.l||(sw?b.bh-a.bh:b.h-a.h)||(b.gw-b.gl)-(a.gw-a.gl)||a.e-b.e);return R}
// final places, from first; level ones share a place. While it is still played: those already out, at the place they have for good
function places(T){const P=[];if(T.o.fmt===2||T.o.fmt===3)return table(T,-1+(T.o.fmt===2?1:0)).map((q,i)=>({e:q.e,p:i+1,q}));
 let at=1;const add=(l,n)=>{l.forEach(e=>P.push({e,p:at}));at+=n===undefined?l.length:n},E=T.M.filter(m=>m.br!=="P"),lost=(b,r)=>{const M=E.filter(m=>m.br===b&&m.rd===r);add(M.filter(m=>m.win>=0).map(m=>m.e[1-m.win]).sort((a,b)=>a-b),M.length)};
 if(!E.length)return P;const ag=T.again!==undefined&&!T.M[T.again].off?T.M[T.again]:null,f=ag||T.M[T.last],of=(m,k)=>m.win<0?[]:[m.e[k?1-m.win:m.win]];add(of(f,0),1);add(of(f,1),1);
 if(T.lr!==undefined)for(let r=T.lr-1;r>=0;r--)lost("L",r);
 else{const t=E.find(m=>m.br==="T");for(let r=T.wr-2;r>=0;r--){if(t&&r===T.wr-2){add(of(t,0),1);add(of(t,1),1)}else lost("W",r)}}
 if(T.pools){const rest=T.pools.flatMap((p,g)=>table(T,g).filter(q=>!T.q.includes(q.e)).map((q,i)=>[i,q.e]));for(let i=0;rest.some(q=>q[0]>=i);i++)add(rest.filter(q=>q[0]===i).map(q=>q[1]))}return P}
const champion=T=>T.over?(places(T)[0]||{e:-1}).e:-1;
// how many players are still in when a match is played: its round is "top 8", "top 3"... Winners' side: as many again are on the
// losers' side. Losers' side: the lowest place its round gives. 0: a pool, a round robin, Swiss
function top(T,m){if(m.br==="F"||m.br==="R")return 2;if(m.br==="T")return 4;if(m.br==="W")return Math.min(T.q?T.q.length:T.n,2**(T.wr-m.rd)*(T.lr!==undefined?2:1));if(m.br!=="L")return 0;let n=2;for(let r=T.lr-1;r>=m.rd;r--)n+=T.M.filter(q=>q.br==="L"&&q.rd===r).length;return n}
function roundName(T,m){if(m.br==="F")return"Grand final";if(m.br==="R")return"Grand final, again";if(m.br==="T")return"Third place";if(m.br==="P")return(m.g>=0&&T.pools.length>1?"Pool "+"ABCDEFGHIJKLMNOPQRSTUVWXYZ"[m.g]+", r":"R")+"ound "+(m.rd+1);
 const D=T.lr!==undefined;if(m.br==="L"){const k=T.lr-1-m.rd;return k===0?"Losers final":k===1?"Losers semifinal":"Losers round "+(m.rd+1)}
 const k=T.wr-1-m.rd;return k===0?D?"Winners final":"Final":k===1?D?"Winners semifinal":"Semifinal":k===2&&!D?"Quarterfinal":(D?"Winners round ":"Round ")+(m.rd+1)}
return{create,report,undo,canUndo,after,leave,table,places,champion,ready,top,roundName,order}})();
