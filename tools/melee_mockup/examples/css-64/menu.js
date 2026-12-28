// The launcher's menu as Cosmetics' pages are drawn (frames, gold plate, the game's text font), on a 2D canvas over the select.
// The drawing functions are the Audio mockup's (docs/cosmetics-audio-2026-12-22.md), unchanged. Needs data.js (the menu's backdrop
// and font, from the disc: never committed).
const MENU=(()=>{const cv=document.getElementById('m'),c=cv.getContext('2d');c.scale(2,2);let T=0;
const im=s=>{const i=new Image();i.src=s;return i};
const back=im('data:image/png;base64,'+BACK_PNG),fontImg=im('data:image/png;base64,'+FONT_PNG);
const rgb=(p,a=1)=>`rgba(${p[0]},${p[1]},${p[2]},${a})`,mix=(p,q,k)=>p.map((v,i)=>Math.round(v+(q[i]-v)*k));
const GOLD=[253,223,115],GOLD2=[203,152,50],LABEL=[214,214,240],WHITE=[255,255,255],DIM=[120,122,150],INK=[46,30,8],VALUE=[255,214,90];
const BLUE={edge:[83,106,237],inner:[100,107,155],fill:[10,9,20]},TEAL={edge:[69,225,225],inner:[100,168,167],fill:[29,58,58]},GREY={edge:[179,179,179],inner:[132,132,136],fill:[9,8,20]};
// ---- text: the game's own font, spaced as launcher.cpp's Font
const tint={};
function sheet(col){const k=col.join();if(tint[k])return tint[k];const t=document.createElement('canvas');t.width=fontImg.width;t.height=fontImg.height;const g=t.getContext('2d');g.drawImage(fontImg,0,0);g.globalCompositeOperation='source-in';g.fillStyle=rgb(col);g.fillRect(0,0,t.width,t.height);return tint[k]=t}
// The packed font has no ' - or \\ : drawn here as small marks, so the wording reads as the game's would.
const MARK={"'":7,"-":12,"\\":12};
const width=(s,px)=>{let w=0;for(const ch of s){const g=MENU_FONT[ch];w+=(g?34.5-(g[1]+g[2]-2):MARK[ch]||13)*px/32}return w};
function raw(s,x,y,px,col,a,skew){const t=sheet(col),k=px/32;c.save();c.globalAlpha*=a;c.transform(1,0,-skew,1,skew*(y+px),0);for(const ch of s){const g=MENU_FONT[ch];if(g){c.drawImage(t,g[0]%16*32,(g[0]>>4)*32,32,32,x-(g[1]-1)*k,y,px,px);x+=(34.5-(g[1]+g[2]-2))*k}else if(MARK[ch]){c.fillStyle=rgb(col);if(ch=="'")c.fillRect(x+1.5*k,y+5*k,3*k,7*k);else if(ch=="-")c.fillRect(x+1*k,y+16*k,9*k,3*k);else{c.beginPath();c.moveTo(x+1*k,y+6*k);c.lineTo(x+4*k,y+6*k);c.lineTo(x+11*k,y+27*k);c.lineTo(x+8*k,y+27*k);c.fill()}x+=MARK[ch]*k}else x+=13*k}c.restore()}
function text(s,x,y,px,col=WHITE,o={}){s=String(s);if(o.fit)while(px>8&&width(s,px)>o.fit)px-=.5;if(o.al)x-=width(s,px)*o.al;if(o.sh!==0)raw(s,x+px*.07,y+px*.07,px,[0,0,16],.7,o.sk??.1);raw(s,x,y,px,col,o.a??1,o.sk??.1);return x+width(s,px)}
const rect=(x0,y0,x1,y1,col,a=1)=>{c.fillStyle=rgb(col,a);c.fillRect(x0,y0,x1-x0,y1-y0)};
const rr=(x0,y0,x1,y1,r)=>{c.beginPath();c.roundRect(x0,y0,x1-x0,y1-y0,r)};
// ---- the menu's frames: a glowing edge, a dark gap, a thin inner line (measured on the launcher's own picture)
function frame(x0,y0,x1,y1,st){c.save();c.shadowColor=rgb(st.edge,.75);c.shadowBlur=12;rr(x0,y0,x1,y1,11);c.fillStyle=rgb(st.edge);c.fill();c.restore();
  rr(x0+5,y0+5,x1-5,y1-5,7);c.fillStyle=rgb(st.fill);c.fill();rr(x0+9,y0+9,x1-9,y1-9,5);c.strokeStyle=rgb(st.inner);c.lineWidth=1.6;c.stroke()}
function plate(x0,x1,y,h,ring=true){const g=c.createLinearGradient(0,y,0,y+h);g.addColorStop(0,rgb(GOLD));g.addColorStop(1,rgb(GOLD2));c.save();c.shadowColor='rgba(255,200,60,.55)';c.shadowBlur=8;c.beginPath();c.moveTo(x0+10,y);c.lineTo(x1,y);c.lineTo(x1,y+h);c.lineTo(x0+10,y+h);c.lineTo(x0,y+h/2);c.closePath();c.fillStyle=g;c.fill();c.restore();
  if(ring){const cx=x1-12,cy=y+h/2,p=.5+.5*Math.sin(T/9);c.beginPath();c.arc(cx,cy,9,0,7);c.strokeStyle=rgb(mix(GOLD,WHITE,p));c.lineWidth=2;c.stroke();c.beginPath();c.arc(cx,cy,3,0,7);c.fillStyle=rgb(INK);c.fill()}}
function title(s){rect(214,30,640,54,[40,48,96],.55);c.beginPath();c.moveTo(214,54);c.lineTo(232,30);c.lineTo(214,30);c.closePath();c.fillStyle=rgb([19,20,19]);c.fill();text(s,34,26,30,[226,226,246],{sk:.22})}
function wrap(s,x,y,px,w,col=WHITE,lh=1.3){for(const para of s.split('\n')){let line='';for(const word of para.split(' ')){const t=line?line+' '+word:word;if(width(t,px)>w&&line){text(line,x,y,px,col,{sk:0});y+=px*lh;line=word}else line=t}text(line,x,y,px,col,{sk:0});y+=px*lh}return y}
function hints(h){let x=38;for(const[b,t]of h){x=text(b,x,438,13,VALUE,{sk:0})+6;x=text(t,x,438,13,[170,172,196],{sk:0})+22}}
return{c,cv,back,text,rect,rr,frame,plate,title,wrap,hints,width,rgb,GOLD,LABEL,WHITE,DIM,INK,VALUE,BLUE,TEAL,GREY,at(t){T=t}}})();
