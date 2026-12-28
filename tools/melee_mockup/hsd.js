// Plays HAL sysdolphin models in WebGL the way Melee's engine does: joints, animation tracks (FObj), texture and
// material animation, morphing meshes, skinning, one texture per material with its TEV block, fog, lights: the
// ambient one and one from a direction, with its highlight on materials that have one, worked out at the vertices as on the console.
"use strict";
const HSD=(()=>{
let gl,P,U,bufs=new Map(),tex=[],W=640,H=480,cam,lights,fog,useFog=true,view,full=false;
const VS=`attribute vec3 p,n;attribute vec2 u;attribute vec4 c;uniform mat4 M,PR;uniform vec4 T0,T1;uniform vec3 V;varying vec2 uv;varying vec4 vc;varying vec3 vn;varying float vz;uniform float refl;uniform vec4 amb,L0,spc;uniform vec3 LD,LH;varying vec3 lt,sp;attribute vec2 u1;uniform vec4 T2,T3;varying vec2 uv1;uniform vec4 PC[2],PP[2];uniform float np;
void main(){vec4 w=M*vec4(p,1.);w.xyz-=V;gl_Position=PR*w;uv=vec2(dot(T0,vec4(u,1.,1.)),dot(T1,vec4(u,1.,1.)));vc=c;vn=mat3(M)*n;vz=-w.z;vec3 N=normalize(vn);float nl=dot(N,LD),nh=max(0.,dot(N,LH)),k=spc.a*.5;lt=min(amb.rgb+L0.rgb*max(0.,nl),1.);sp=nl<0.?vec3(0.):spc.rgb*min(L0.rgb*nh*nh/(k+(1.-k)*nh*nh),1.);
uv1=vec2(dot(T2,vec4(u1,1.,1.)),dot(T3,vec4(u1,1.,1.)));
if(np>.5){vec3 D=vec3(0.),Q=vec3(0.);for(int i=0;i<2;i++){vec3 d=PP[i].xyz-w.xyz;float r=length(d);d/=r;float m=dot(N,d);D+=PC[i].rgb*max(0.,m)/(1.+PP[i].w*r);
 vec3 H=normalize(d-normalize(w.xyz));float h=max(0.,dot(N,H));if(m>0.)Q+=PC[i].rgb*h*h/(k+(1.-k)*h*h);}lt=min(amb.rgb+D,1.);sp=spc.rgb*min(Q,1.);}if(refl>.5){vec3 q=normalize(vn);uv=vec2(q.x*.5+.5,.5-q.y*.5);}}`;
const FS=`precision highp float;varying vec2 uv;varying vec4 vc;varying vec3 vn;varying float vz;uniform sampler2D S;uniform vec4 mat,FC;uniform vec3 fogp;varying vec3 lt,sp;varying vec2 uv1;uniform sampler2D S1;uniform ivec2 o1;uniform float b1;uniform vec2 a1;uniform vec4 kk,t0;uniform ivec4 op;uniform ivec4 md;uniform float bl;uniform vec4 tint;
void main(){vec3 c=md.x==2?vc.rgb:mat.rgb;float a=md.x==2?vc.a:mat.a;
if(op.x>=0){vec4 t=texture2D(S,uv);vec3 tc=t.rgb;float ta=t.a;
 if(op.z==1)tc=mix(t0.rgb,kk.rgb,t.rgb);else if(op.z==2)tc=mix(kk.rgb,t0.rgb,t.rgb);else if(op.z==3)tc=t.aaa;
 if(op.w==1)ta=kk.a*t.a;else if(op.w==2)ta=mix(t0.a,kk.a,t.a);
 if(op.x==1)c=mix(c,tc,ta);else if(op.x==2)c=mix(c,tc,tc);else if(op.x==3)c=mix(c,tc,bl);else if(op.x==4)c*=tc;else if(op.x==5)c=tc;else if(op.x==7)c+=tc;else if(op.x==8)c-=tc;
 if(op.y==1)a=mix(a,ta,ta);else if(op.y==2)a=mix(a,ta,bl);else if(op.y==3)a*=ta;else if(op.y==4)a=ta;else if(op.y==6)a+=ta;else if(op.y==7)a-=ta;}
if(o1.x>=0){vec4 t=texture2D(S1,uv1);t.a=mix(a1.x,a1.y,t.a);if(o1.x==1)c=mix(c,t.rgb,t.a);else if(o1.x==2)c=mix(c,t.rgb,t.rgb);else if(o1.x==3)c=mix(c,t.rgb,b1);else if(o1.x==4)c*=t.rgb;else if(o1.x==5)c=t.rgb;else if(o1.x==7)c+=t.rgb;else if(o1.x==8)c-=t.rgb;
 if(o1.y==1)a=mix(a,t.a,t.a);else if(o1.y==2)a=mix(a,t.a,b1);else if(o1.y==3)a*=t.a;else if(o1.y==4)a=t.a;}
c=clamp(c,0.,1.);a=clamp(a,0.,1.);
if(md.y==1)c*=lt;
if(md.w==1)c=min(c+sp,1.);
c*=tint.rgb;a*=tint.a;if(a<=.002)discard;
if(md.z==1)c=mix(c,FC.rgb,clamp((vz-fogp.x)/(fogp.y-fogp.x),0.,1.));
gl_FragColor=vec4(c,a);}`;
function sh(t,s){const o=gl.createShader(t);gl.shaderSource(o,s);gl.compileShader(o);if(!gl.getShaderParameter(o,gl.COMPILE_STATUS))throw gl.getShaderInfoLog(o);return o}
function init(g){gl=g;P=gl.createProgram();gl.attachShader(P,sh(gl.VERTEX_SHADER,VS));gl.attachShader(P,sh(gl.FRAGMENT_SHADER,FS));["p","n","u","c","u1"].forEach((a,i)=>gl.bindAttribLocation(P,i,a));gl.linkProgram(P);gl.useProgram(P);
 U={};for(const n of "M PR T0 T1 V S mat amb L0 LD LH spc FC fogp kk t0 op md bl tint refl S1 o1 b1 a1 T2 T3 PC PP np".split(" "))U[n]=gl.getUniformLocation(P,n);gl.enable(gl.BLEND);gl.enableVertexAttribArray(0);gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL,false)}
// ---- textures: [w,h,RGBA8 bytes]
function addTex(w,h,data){const t=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,t);gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,w,h,0,gl.RGBA,gl.UNSIGNED_BYTE,data);
 const pot=!(w&(w-1))&&!(h&(h-1));tex.push({t,w,h,pot});for(const k of[gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])gl.texParameteri(gl.TEXTURE_2D,k,gl.LINEAR);return tex.length-1}
function setWrap(s,t,p){const m=[gl.CLAMP_TO_EDGE,gl.REPEAT,gl.MIRRORED_REPEAT];gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,p?m[s]:m[0]);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,p?m[t]:m[0])}
// ---- HSD_FObjInterpretAnim: keys [frame,op,value,slope]
function ev(k,f){let oi=1,op=1,p0=0,p1=0,d0=0,d1=0,t0=0,t1=0,sl=0;
 for(let i=0;i<k.length;i++){const q=k[i];if(q[1]!==5&&t1>f&&i>0)break;oi=op;op=q[1];
  if(op===1||op===2){p0=p1;p1=q[2];if(!sl){d0=d1;d1=0}sl=0;t0=t1;t1=q[0]}
  else if(op===3){p0=p1;d0=d1;p1=q[2];d1=0;t0=t1;t1=q[0]}
  else if(op===4){p0=p1;p1=q[2];d0=d1;d1=q[3];t0=t1;t1=q[0]}
  else if(op===5){d0=d1;d1=q[3];op=oi;sl=1;continue}
  else{p0=p1=q[2];t0=t1;t1=q[0]}
  if(t1>f)break;oi=op}
 if(f>=t1)return p1;if(t1===t0||oi===1||oi===6)return p0;const T=t1-t0,x=f-t0;if(oi===2)return p0+(p1-p0)*x/T;
 const s=x/T,s2=s*s,s3=s2*s;return p0*(2*s3-3*s2+1)+p1*(3*s2-2*s3)+(d0*(s3-2*s2+s)+d1*(s3-s2))*T}
const tr=(a,f,cb)=>{if(a)for(const q of a.tr)if(q.k.length)cb(q.t,ev(q.k,f))};
// ---- matrices, column major
const mul=(a,b)=>{const o=new Float32Array(16);for(let c=0;c<4;c++)for(let r=0;r<4;r++)o[c*4+r]=a[r]*b[c*4]+a[4+r]*b[c*4+1]+a[8+r]*b[c*4+2]+a[12+r]*b[c*4+3];return o};
function srt(s,r,t){const[cx,cy,cz]=r.map(Math.cos),[sx,sy,sz]=r.map(Math.sin);return new Float32Array([s[0]*cy*cz,s[0]*cy*sz,-s[0]*sy,0,s[1]*(sx*sy*cz-cx*sz),s[1]*(sx*sy*sz+cx*cz),s[1]*sx*cy,0,s[2]*(cx*sy*cz+sx*sz),s[2]*(cx*sy*sz-sx*cz),s[2]*cx*cy,0,t[0],t[1],t[2],1])}
function inv(m){const a=m,o=new Float32Array(16),d=a[0]*(a[5]*a[10]-a[6]*a[9])-a[4]*(a[1]*a[10]-a[2]*a[9])+a[8]*(a[1]*a[6]-a[2]*a[5]),i=1/d;
 o[0]=(a[5]*a[10]-a[6]*a[9])*i;o[1]=(a[2]*a[9]-a[1]*a[10])*i;o[2]=(a[1]*a[6]-a[2]*a[5])*i;o[4]=(a[6]*a[8]-a[4]*a[10])*i;o[5]=(a[0]*a[10]-a[2]*a[8])*i;o[6]=(a[2]*a[4]-a[0]*a[6])*i;o[8]=(a[4]*a[9]-a[5]*a[8])*i;o[9]=(a[1]*a[8]-a[0]*a[9])*i;o[10]=(a[0]*a[5]-a[1]*a[4])*i;
 for(let r=0;r<3;r++)o[12+r]=-(o[r]*a[12]+o[4+r]*a[13]+o[8+r]*a[14]);o[15]=1;return o}
// ---- pose. o: {f, jf:{joint:frame for it and below}, t:[x,y,z or null], s:[..], hide:Set, jt:{joint:[x,y,z]}, js, jr: its scale, turn, tint}
function pose(m,o){const n=m.length,F=new Array(n),X=new Array(n),V=new Array(n),PS=new Array(n);
 for(let i=0;i<n;i++){const j=m[i];F[i]=o.jf&&o.jf[i]!==undefined?o.jf[i]:j.p<0?(o.f||0):F[j.p];
  let r=j.r.slice(),s=j.s.slice(),t=j.t.slice(),vis=!(j.fl&16)||(o.show===1),br=1;
  tr(j.an,F[i],(k,v)=>{if(k<=3)r[k-1]=v;else if(k>=5&&k<=7)t[k-5]=v;else if(k>=8&&k<=10)s[k-8]=v;else if(k===11)vis=v>=.5;else if(k===12){vis=v>=.5;br=vis}});
  if(j.p<0){if(o.t)for(let k=0;k<3;k++)if(o.t[k]!=null)t[k]=o.t[k];if(o.s)for(let k=0;k<3;k++)if(o.s[k]!=null)s[k]=o.s[k]}
  if(o.jt&&o.jt[i])for(let k=0;k<3;k++)if(o.jt[i][k]!=null)t[k]=o.jt[i][k];
  if(o.js&&o.js[i])for(let k=0;k<3;k++)if(o.js[i][k]!=null)s[k]=o.js[i][k];
  if(o.jr&&o.jr[i])for(let k=0;k<3;k++)if(o.jr[i][k]!=null)r[k]=o.jr[i][k];
  if(o.hide&&o.hide.has(i))br=vis=0;
  const pv=j.p<0?1:PS[j.p];PS[i]=pv&&br;V[i]=pv&&vis;const L=srt(s,r,t);X[i]=j.p<0?(o.root?mul(o.root,L):L):mul(X[j.p],L)}
 return{F,X,V}}
function buf(key,data,idx,dyn){let b=bufs.get(key);const T=idx?gl.ELEMENT_ARRAY_BUFFER:gl.ARRAY_BUFFER;if(!b){b=gl.createBuffer();bufs.set(key,b);gl.bindBuffer(T,b);gl.bufferData(T,data(),dyn?gl.DYNAMIC_DRAW:gl.STATIC_DRAW)}else{gl.bindBuffer(T,b);if(dyn)gl.bufferData(T,data(),gl.DYNAMIC_DRAW)}return b}
let uid=0;const BF=()=>[gl.ZERO,gl.ONE,gl.SRC_COLOR,gl.ONE_MINUS_SRC_COLOR,gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.DST_ALPHA,gl.ONE_MINUS_DST_ALPHA];
const I=new Float32Array([1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]);
function draw(m,o){const q=pose(m,o);
 for(let i=0;i<m.length;i++){if(!q.V[i])continue;const j=m[i];
  j.d.forEach((d,di)=>{if(o.hd&&o.hd.has(i+","+di))return;if(d.nz)gl.depthMask(false);if(d.zo)gl.colorMask(false,false,false,false);const f=q.F[i],mf=o.df&&o.df[i+","+di]!==undefined?o.df[i+","+di]:f;
   const mat=d.dif.slice(0,3),amb=d.amb.slice(0,3);let al=d.al;
   tr(d.an,mf,(k,v)=>{if(k<=3)amb[k-1]=255*v|0;else if(k<=6)mat[k-4]=255*v|0;else if(k===10)al=1-v});
   const x=d.tex[0];gl.uniform4f(U.mat,mat[0]/255,mat[1]/255,mat[2]/255,al);let cop=-1,aop=0,tc=0,ta=0;
   if(x){let im=x.im,bl=x.bl,tl=0,ti=-1,R=x.rot.slice(),S=x.scl.slice(),T=x.tra.slice(),kk=x.tev?x.tev.k.slice():[0,0,0,0],t0=x.tev?x.tev.t0.slice():[0,0,0,0];
    tr(x.an,f,(k,v)=>{if(k===1)ti=v|0;else if(k===10)tl=v|0;else if(k===2)T[0]=v;else if(k===3)T[1]=v;else if(k===4)S[0]=v;else if(k===5)S[1]=v;else if(k>=6&&k<=8)R[k-6]=v;else if(k===9||k===24)bl=v;else if(k>=12&&k<=15)kk[k-12]=255*v|0;else if(k>=16&&k<=19)t0[k-16]=255*v|0});
    if(x.tb&&(ti>=0||x.nt)){const k=Math.max(ti,0)+","+tl;if(x.tb[k]!==undefined)im=x.tb[k]}
    if(o.im&&o.im[i]!==undefined)im=o.im[i];
    const X2=tex[im];gl.bindTexture(gl.TEXTURE_2D,X2.t);let sw=x.ws,tw=x.wt;setWrap(sw,tw,X2.pot);
    const rp=o.rep&&o.rep[i]||[x.rs,x.rt],sx=Math.abs(S[0])<1e-7?0:rp[0]/S[0],sy=Math.abs(S[1])<1e-7?0:rp[1]/S[1],a=-R[2],ca=Math.cos(a),sa=Math.sin(a),tx=-T[0],ty=-(T[1]+(x.wt===2?S[1]/x.rt:0));
    gl.uniform4f(U.T0,sx*ca,-sx*sa,0,sx*(ca*tx-sa*ty));gl.uniform4f(U.T1,sy*sa,sy*ca,0,sy*(sa*tx+ca*ty));
    cop=(x.fl>>16)&15;aop=(x.fl>>20)&15;if(x.tev){const c=x.tev.b.slice(8,12),ac=x.tev.act>>>0;if(ac&0x40000000)tc=c[0]===133?1:c[0]===128?2:c[3]===8?0:0;if(ac&0x80000000&&x.tev.b[13]===67)ta=x.tev.b[12]===68?2:1}   /* 2: from t0 to k by the picture, so k 0 and t0 255 turn it inside out (the select's lower shutters) */
    gl.uniform4f(U.kk,kk[0]/255,kk[1]/255,kk[2]/255,kk[3]/255);gl.uniform4f(U.t0,t0[0]/255,t0[1]/255,t0[2]/255,t0[3]/255);gl.uniform1f(U.bl,bl)}
   const y=full&&d.tex[1];if(y){const X3=tex[y.im];gl.activeTexture(gl.TEXTURE1);gl.bindTexture(gl.TEXTURE_2D,X3.t);setWrap(y.ws,y.wt,X3.pot);gl.activeTexture(gl.TEXTURE0);gl.uniform1i(U.S1,1);
    gl.uniform4f(U.T2,y.rs/y.scl[0],0,0,-y.tra[0]*y.rs/y.scl[0]);gl.uniform4f(U.T3,0,y.rt/y.scl[1],0,-y.tra[1]*y.rt/y.scl[1]);gl.uniform2i(U.o1,(y.fl>>16)&15,(y.fl>>20)&15);gl.uniform1f(U.b1,y.bl);let A0=0,A1=1;if(y.tev&&(y.tev.act>>>0)&0x80000000&&y.tev.b[12]===68&&y.tev.b[13]===67){A0=y.tev.t0[3]/255;A1=y.tev.k[3]/255;tr(y.an,f,(k,v)=>{if(k===15)A1=v;else if(k===19)A0=v})}gl.uniform2f(U.a1,A0,A1)}else gl.uniform2i(U.o1,-1,0);
   gl.uniform4i(U.op,cop,aop,tc,ta);gl.uniform1f(U.refl,x&&(x.fl&15)===1?1:0);const lit=(d.rm&4)?1:0;gl.uniform4i(U.md,d.rm&3,lit,useFog&&fog?1:0,(d.rm&8)&&lights.spec?1:0);
   if((d.rm&8)&&lights.spec){const at=q.X[i],v=cam.eye.map((e,k)=>e-at[12+k]),n=Math.hypot(...v)||1,h=lights.dir.map((e,k)=>e+v[k]/n),hn=Math.hypot(...h)||1;gl.uniform3f(U.LH,...h.map(e=>e/hn));gl.uniform4f(U.spc,d.spc[0]/255,d.spc[1]/255,d.spc[2]/255,d.shi)}else gl.uniform4f(U.spc,0,0,0,2);
   if(lit){const A=lights.amb;gl.uniform4f(U.amb,amb[0]*A[0]/65025,amb[1]*A[1]/65025,amb[2]*A[2]/65025,1)}
   const tn=o.tint||[1,1,1,1];gl.uniform4f(U.tint,tn[0],tn[1],tn[2],tn[3]);
   const pe=d.pe,B=BF();if(pe&&pe[4]===1)gl.blendFuncSeparate(B[pe[5]],B[pe[6]],gl.ZERO,gl.ONE);else gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ZERO,gl.ONE);
   for(const g of d.mesh){if(!g.id)g.id=++uid;const nv=g.pos.length/3;let M=q.X[i];
    if(g.shape){const w=g.san?(()=>{let r=0;tr(g.san,f,(k,v)=>r=v);return r})():0;morph(g,w);buf(g.id+"p",()=>g.mp,0,1)}
    else if(g.env){M=I;skin(m,q,i,g);buf(g.id+"p",()=>g.mp,0,1)}else buf(g.id+"p",()=>new Float32Array(g.pos));
    gl.vertexAttribPointer(0,3,gl.FLOAT,false,0,0);
    const nr=g.mn||g.nrm;if(nr){buf(g.id+"n",()=>g.mn||new Float32Array(g.nrm),0,!!g.mn);gl.enableVertexAttribArray(1);gl.vertexAttribPointer(1,3,gl.FLOAT,false,0,0)}else{gl.disableVertexAttribArray(1);gl.vertexAttrib3f(1,0,0,1)}
    if(g.uv0){buf(g.id+"u",()=>new Float32Array(g.uv0));gl.enableVertexAttribArray(2);gl.vertexAttribPointer(2,2,gl.FLOAT,false,0,0)}else{gl.disableVertexAttribArray(2);gl.vertexAttrib2f(2,0,0)}
    const v2=y&&(y.src===5?g.uv1:g.uv0);if(v2){buf(g.id+"w",()=>new Float32Array(v2));gl.enableVertexAttribArray(4);gl.vertexAttribPointer(4,2,gl.FLOAT,false,0,0)}else gl.disableVertexAttribArray(4);
    if(g.col){buf(g.id+"c",()=>new Uint8Array(g.col));gl.enableVertexAttribArray(3);gl.vertexAttribPointer(3,4,gl.UNSIGNED_BYTE,true,0,0)}else{gl.disableVertexAttribArray(3);gl.vertexAttrib4f(3,1,1,1,1)}
    buf(g.id+"i",()=>new Uint16Array(g.tri),1);gl.uniformMatrix4fv(U.M,false,M);
    if(g.fl&0xC000){gl.enable(gl.CULL_FACE);gl.frontFace(gl.CW);gl.cullFace((g.fl&0x8000)?gl.BACK:gl.FRONT)}else gl.disable(gl.CULL_FACE);
    gl.drawElements(gl.TRIANGLES,g.tri.length,gl.UNSIGNED_SHORT,0)}if(d.nz)gl.depthMask(true);if(d.zo)gl.colorMask(true,true,true,true)})}
 return q}
function morph(g,w){const s=g.shape,n=s.pi.length;if(!g.mp){g.mp=new Float32Array(n*3);if(s.n.length)g.mn=new Float32Array(n*3)}
 const last=s.p.length-1;w=Math.max(0,Math.min(last,w));const a=Math.min(w|0,last),b=Math.min(a+1,last),k=w-a;
 for(let i=0;i<n;i++){const A=s.p[a][s.pi[i]],B=s.p[b][s.pi[i]];for(let c=0;c<3;c++)g.mp[i*3+c]=A[c]+(B[c]-A[c])*k;if(g.mn){const C=s.n[a][s.ni[i]],D=s.n[b][s.ni[i]];for(let c=0;c<3;c++)g.mn[i*3+c]=C[c]+(D[c]-C[c])*k}}}
const m34=a=>new Float32Array([a[0],a[4],a[8],0,a[1],a[5],a[9],0,a[2],a[6],a[10],0,a[3],a[7],a[11],1]);
function skin(m,q,ji,g){const E=g.env;if(!g.mp){g.mp=new Float32Array(g.pos.length);if(g.nrm)g.mn=new Float32Array(g.nrm.length)}
 // the node's own matrix (HSD _HSD_mkEnvelopeModelNodeMtx)
 let R=null;if(!(m[ji].fl&2)){let x=ji;while(x>=0&&!(m[x].fl&3))x=m[x].p;if(x===ji)R=m[x].ib?inv(m34(m[x].ib)):null;else if(x>=0)R=(m[x].fl&2)?mul(inv(q.X[x]),q.X[ji]):mul(inv(mul(q.X[x],m34(m[x].ib))),q.X[ji])}
 const Ms=E.l.map(l=>{let o=new Float32Array(16);for(const[jx,w]of l){let A=q.X[jx];if(w<1&&m[jx].ib)A=mul(A,m34(m[jx].ib));for(let k=0;k<16;k++)o[k]+=A[k]*w}return R?mul(o,R):o});
 for(let i=0;i<g.pos.length/3;i++){const M=Ms[E.i[i]],x=g.pos[i*3],y=g.pos[i*3+1],z=g.pos[i*3+2];for(let c=0;c<3;c++)g.mp[i*3+c]=M[c]*x+M[4+c]*y+M[8+c]*z+M[12+c];if(g.mn){const u=g.nrm[i*3],v=g.nrm[i*3+1],w=g.nrm[i*3+2];for(let c=0;c<3;c++)g.mn[i*3+c]=M[c]*u+M[4+c]*v+M[8+c]*w}}}
// s.full: a second picture on a material, and the scene's point lights lit from where they stand (left off, one direction and one picture)
function scene(s){full=!!s.full;const pl=full?s.lights.filter(l=>(l.fl&3)===2&&l.pos).slice(0,2):[];gl.uniform1f(U.np,pl.length?1:0);
 if(pl.length){gl.uniform4fv(U.PC,[0,1].flatMap(i=>pl[i]?pl[i].c.map(v=>v/255):[0,0,0,0]));gl.uniform4fv(U.PP,[0,1].flatMap(i=>pl[i]?[...pl[i].pos.map((v,k)=>v-s.cam.eye[k]),pl[i].k||0]:[0,0,1,0]))}
 cam=s.cam;fog=s.fog;lights={amb:[0,0,0,255],dir:[0,0,1],c:[255,255,255,255]};for(const l of s.lights)if(full&&l.fl&32)continue;else if((l.fl&3)===0)lights.amb=l.c;else if(l.pos){const n=Math.hypot(...l.pos);lights.dir=l.pos.map(v=>v/n);lights.c=l.c;lights.spec=!!(l.fl&8)}
 const f=1/Math.tan(cam.p[0]*Math.PI/360),a=cam.p[1],N=cam.near,Fr=cam.far;
 gl.uniformMatrix4fv(U.PR,false,new Float32Array([f/a,0,0,0,0,f,0,0,0,0,-(Fr+N)/(Fr-N),-1,0,0,-2*Fr*N/(Fr-N),0]));gl.uniform3f(U.V,...cam.eye);
 gl.uniform4f(U.L0,...lights.c.map(v=>v/255));gl.uniform3f(U.LD,...lights.dir);if(fog){gl.uniform4f(U.FC,...fog.c.map(v=>v/255));gl.uniform3f(U.fogp,fog.start,fog.end,0)}}
// ---- text and flat quads, in the menu's 640x480 units: x right, y down; projected on the z=0 plane like HSD_SisLib
let qb;function quads(t,arr,rgba,opt){opt=opt||{};if(!qb)qb=gl.createBuffer();gl.bindBuffer(gl.ARRAY_BUFFER,qb);gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(arr),gl.DYNAMIC_DRAW);
 gl.vertexAttribPointer(0,3,gl.FLOAT,false,20,0);gl.enableVertexAttribArray(2);gl.vertexAttribPointer(2,2,gl.FLOAT,false,20,12);gl.disableVertexAttribArray(1);gl.disableVertexAttribArray(3);gl.vertexAttrib4f(3,1,1,1,1);
 gl.uniformMatrix4fv(U.M,false,opt.M||I);gl.uniform4f(U.T0,1,0,0,0);gl.uniform4f(U.T1,0,1,0,0);gl.uniform4f(U.mat,...rgba);gl.uniform4f(U.tint,1,1,1,1);gl.uniform1f(U.refl,0);
 if(t>=0){gl.bindTexture(gl.TEXTURE_2D,tex[t].t);setWrap(0,0,false);gl.uniform4i(U.op,opt.rgb?4:6,3,0,0)}else gl.uniform4i(U.op,-1,0,0,0);gl.uniform4i(U.md,1,0,0,0);gl.uniform2i(U.o1,-1,0);gl.disableVertexAttribArray(4);
 if(opt.env){setWrap(opt.ws||0,opt.wt||0,tex[t].pot);gl.uniform4i(U.op,5,3,1,2);if(opt.tail){gl.uniform4i(U.md,2,0,0,0);buf("tail",()=>new Float32Array(opt.tail),0,1);gl.enableVertexAttribArray(3);gl.vertexAttribPointer(3,4,gl.FLOAT,false,0,0)}else gl.uniform4f(U.mat,1,1,1,1);gl.uniform4f(U.kk,...rgba);gl.uniform4f(U.t0,...opt.env)}   // a particle: from env to rgba by the picture
 gl.blendFuncSeparate(gl.SRC_ALPHA,opt.add?gl.ONE:gl.ONE_MINUS_SRC_ALPHA,gl.ZERO,gl.ONE);gl.disable(gl.CULL_FACE);gl.drawArrays(gl.TRIANGLES,0,arr.length/5)}
// draws into a picture of its own, with depth: HSD.target("name", 256, 320, [r,g,b], () => {...}) gives the picture (its v runs up)
const targets={};function target(name,w,h,back,fn){let T=targets[name];const old=gl.getParameter(gl.VIEWPORT);
 if(!T||T.w!==w||T.h!==h){T=targets[name]={w,h,tex:addTex(w,h,null),f:gl.createFramebuffer()};const d=gl.createRenderbuffer();gl.bindRenderbuffer(gl.RENDERBUFFER,d);gl.renderbufferStorage(gl.RENDERBUFFER,gl.DEPTH_COMPONENT16,w,h);
  gl.bindFramebuffer(gl.FRAMEBUFFER,T.f);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,tex[T.tex].t,0);gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.RENDERBUFFER,d)}
 gl.bindFramebuffer(gl.FRAMEBUFFER,T.f);gl.viewport(0,0,w,h);gl.clearColor(...back,1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);gl.enable(gl.DEPTH_TEST);gl.depthFunc(gl.LEQUAL);
 fn();gl.disable(gl.DEPTH_TEST);gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.viewport(...old);return T.tex}
return{init,target,addTex,draw,pose,scene,quads,ev,tex,srt,mul,inv,setFog:v=>useFog=v,resetTex:()=>{tex.length=0}}})();
// HSD_SisLib text (hsd_3A76.c): 32x32 glyph tiles, each glyph's own side bearings when kerning is on.
// o: {x,y (box corner), bw,bh box, fs:[x,y] font_size, sc:[x,y] text scale, sp letter spacing, al 0|1|2, fit, col:[r,g,b,a], clip:[x0,y0,x1,y1]}
const SIS=(()=>{let F,T;const W=(s,o)=>{const sx=o.sc?o.sc[0]:1,sp=o.sp||0;let w=0;for(const c of s){if(c===" "){w+=sx*(16+sp);continue}const g=F[c]||F["?"];w+=sx*(32+sp)-(o.kern===0?0:sx*(g[1]+g[2]-2))}return w-sp};
return{init(f){F=f.g;T=f.tex},width:(s,o)=>W(s,o)*(o.fs?o.fs[0]:1),
quads(s,o){const q=[],fx=o.fs?o.fs[0]:1,fy=o.fs?o.fs[1]:1,sx=o.sc?o.sc[0]:1,sy=o.sc?o.sc[1]:1,sp=o.sp||0,w=W(s,o),bw=o.bw===undefined?0:o.bw;let k=1,cw=0;
 if(o.fit&&bw<w)k=bw/w;else if(o.al===1)cw=.5*(bw-w);else if(o.al===2)cw=bw-w;
 const tx=T.w,ty=T.h;for(const c of s){if(c===" "){cw+=k*sx*(16+sp);continue}const g=F[c]||F["?"];let x=cw*fx+o.x;const kern=o.kern!==0;if(kern)x-=fx*sx*(g[1]-1)*(o.fit?k:1);let x1=x+k*32*sx*fx,y=o.y,y1=y+32*sy*fy;
  let u0=(g[0]%32)*32,v0=(g[0]>>5)*32,u1=u0+32,v1=v0+32;u0+=.01;v0+=.01;u1-=.01;v1-=.01;const C=o.clip;let X0=x,X1=x1,Y0=y,Y1=y1;
  if(C){if(X1<C[0]||X0>C[2]||Y1<C[1]||Y0>C[3]){cw+=k*(sx*(32+sp)-(kern?sx*(g[1]+g[2]-2):0));continue}const du=(u1-u0)/(x1-x),dv=(v1-v0)/(y1-y);if(X0<C[0]){u0+=(C[0]-X0)*du;X0=C[0]}if(X1>C[2]){u1-=(X1-C[2])*du;X1=C[2]}if(Y0<C[1]){v0+=(C[1]-Y0)*dv;Y0=C[1]}if(Y1>C[3]){v1-=(Y1-C[3])*dv;Y1=C[3]}}
  q.push([X0,Y0,X1,Y1,u0/tx,v0/ty,u1/tx,v1/ty]);cw+=k*(sx*(32+sp)-(kern?sx*(g[1]+g[2]-2):0))}return q}}})();
// menu coordinates (640x480, y down) to the scene's z=0 plane, where one screen of the 25-degree camera at 106 lies
const PX=2*106*Math.tan(25*Math.PI/360)/480;const wx=x=>(x-320)*PX,wy=y=>(240-y)*PX;
function rects(t,rs,col,opt){const a=[];const z=(opt&&opt.z)||0;for(const r of rs){const[x0,y0,x1,y1,u0=0,v0=0,u1=1,v1=1]=r,A=[wx(x0),wy(y0),z,u0,v0],B=[wx(x1),wy(y0),z,u1,v0],C=[wx(x1),wy(y1),z,u1,v1],E=[wx(x0),wy(y1),z,u0,v1];a.push(...A,...B,...C,...A,...C,...E)}if(a.length)HSD.quads(t,a,col,opt)}
function text(s,o){rects(FONT,SIS.quads(String(s),o),o.col||[1,1,1,1],o)}
let FONT=0;
