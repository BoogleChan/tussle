// Ubershaders (gx_ubershader.h). Every block below mirrors a block of gx_shader.cpp's
// generate_vertex_shader / generate_pixel_shader with the uid's choices read at run time; keep the
// two in step (a change to one is a change to the other, and tests/ubershader/ must pass again).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "gx_ubershader.h"

#include <cstring>

namespace gx {

void fill_uber_constants(const VSUid& vs, const PSUid& ps, UberConstants& o) {
  std::memset(&o, 0, sizeof o);
  o.vs[0][0] = vs.components; o.vs[0][1] = vs.numTexGens; o.vs[0][2] = vs.numColorChans; o.vs[0][3] = vs.xf_regs[0x12] & 1;
  for (int i = 0; i < 4; ++i) o.vs[1][i] = vs.xf_regs[0x0E + i];
  for (int i = 0; i < 8; ++i) { o.vs[2 + i / 4][i % 4] = vs.xf_regs[0x40 + i]; o.vs[4 + i / 4][i % 4] = vs.xf_regs[0x50 + i]; }
  const BPMemory& b = ps.bp;
  o.ps[0][0] = b.reg[BP_GENMODE]; o.ps[0][1] = ps.numTexGens; o.ps[0][2] = b.reg[BP_IREF]; o.ps[0][3] = b.reg[BP_ALPHACOMPARE];
  o.ps[1][0] = b.reg[BP_ZTEX2]; o.ps[1][1] = b.reg[BP_FOGPARAM3]; o.ps[1][2] = b.reg[BP_FOGRANGE]; o.ps[1][3] = b.reg[BP_ZCOMPARE];
  o.ps[2][0] = b.reg[BP_ZMODE];
  for (int s = 0; s < 16; ++s) {
    o.env[s][0] = b.reg[BP_TEV_COLOR_ENV + 2 * s]; o.env[s][1] = b.reg[BP_TEV_ALPHA_ENV + 2 * s]; o.env[s][2] = b.reg[BP_IND_CMD + s];
  }
  for (int i = 0; i < 8; ++i) { o.ref[i][0] = b.reg[BP_TREF + i]; o.ref[i][1] = b.reg[BP_TEV_KSEL + i]; }
}

bool uber_needs_depth_out(const PSUid& ps) {
  const BPMemory& bp = ps.bp;
  const bool ztest = bp.zmode() & 1;
  const bool early_ztest = ((bp.zcontrol() >> 6) & 1) && ztest;
  return bits(bp.ztex2(), 2, 2) != 0 && ztest && !early_ztest;
}

namespace {

// Vulkan (SPIR-V from DXC) puts it at binding 4 (gx_vulkan.cpp kBindingUber): b2 would land on the
// textures' binding 2 there.
const char* kUberBlock =
    "#if defined(__SHADER_TARGET_MAJOR) && __SHADER_TARGET_MAJOR >= 6\n[[vk::binding(4)]]\n#endif\n"
    "cbuffer UberBlock : register(b2) {\n"
    "uint4 ub_vs[6];\nuint4 ub_ps[3];\nuint4 ub_env[16];\nuint4 ub_ref[8];\n};\n"
    "uint ubits(uint v, uint lo, uint n) { return (v >> lo) & ((1u << n) - 1u); }\n";

// ---------------------------------------------------------------- vertex shader
const char* kVertex = R"(
cbuffer VSBlock : register(b0) {
float4 projection[4];
float4 depthparams;
float4 viewparams;
float4 pointparams;
float4 materials[4];
float4 lights[40];
float4 texmatrices[24];
float4 transformmatrices[64];
float4 normalmatrices[32];
float4 posttransformmatrices[64];
};
struct VS_OUTPUT {
float4 pos : SV_Position;
float4 colors_0 : COLOR0;
float4 colors_1 : COLOR1;
float3 tex0 : TEXCOORD0;
float3 tex1 : TEXCOORD1;
float3 tex2 : TEXCOORD2;
float3 tex3 : TEXCOORD3;
float3 tex4 : TEXCOORD4;
float3 tex5 : TEXCOORD5;
float3 tex6 : TEXCOORD6;
float3 tex7 : TEXCOORD7;
float4 clipPos : TEXCOORD8;
};
#define VB_HAS_NRM0 (1u << 10)
#define VB_HAS_COL0 (1u << 13)
#define VB_HAS_TEXMTXIDX0 (1u << 1)
#define VB_HAS_UV0 (1u << 15)

// gen_lighting's colour source for channel j: the vertex's colour j, else colour 0, else white.
float4 lit_source(uint components, uint j, float4 color0, float4 color1) {
  if (components & (VB_HAS_COL0 << j)) return round((j == 0u ? color0 : color1) * 255.0);
  if (components & VB_HAS_COL0) return round(color0 * 255.0);
  return float4(255.0, 255.0, 255.0, 255.0);
}

// gen_light, its attenuation and diffuse functions read from the channel control.
float4 lit_light(float4 lacc, uint index, uint attnfunc, uint diffusefunc, bool alpha, float4 pos, float3 _norm0) {
  float3 ldir = lights[5*index+3].xyz - pos.xyz;
  float attn = 0.0, dist, dist2;
  if (attnfunc == 0u || attnfunc == 2u) {
    ldir = normalize(ldir);
    attn = 1.0;
    if (length(ldir) == 0.0)
       ldir = _norm0;
  } else if (attnfunc == 1u) {
    ldir = normalize(ldir);
    attn = (dot(_norm0, ldir) >= 0.0) ? max(0.0, dot(_norm0, lights[5*index+4].xyz)) : 0.0;
    if (diffusefunc == 0u)
      attn = max(0.0, dot(lights[5*index+1].xyz, float3(1.0, attn, attn*attn))) / dot((lights[5*index+2].xyz), float3(1.0, attn, attn*attn));
    else
      attn = max(0.0, dot(lights[5*index+1].xyz, float3(1.0, attn, attn*attn))) / dot(normalize(lights[5*index+2].xyz), float3(1.0, attn, attn*attn));
  } else {
    dist2 = dot(ldir, ldir);
    dist = sqrt(dist2);
    ldir = ldir / dist;
    attn = max(0.0, dot(ldir, lights[5*index+4].xyz));
    attn = max(0.0, dot(lights[5*index+1].xyz, float3(1.0, attn, attn*attn))) / dot(lights[5*index+2].xyz, float3(1.0,dist,dist2));
  }
  if (diffusefunc == 0u) {
    if (alpha) lacc.a += round(attn * lights[5*index].a);
    else lacc.rgb += round(attn * lights[5*index].rgb);
  } else if (diffusefunc == 1u) {
    if (alpha) lacc.a += round(attn * (dot(ldir, _norm0)) * lights[5*index].a);
    else lacc.rgb += round(attn * (dot(ldir, _norm0)) * lights[5*index].rgb);
  } else {
    if (alpha) lacc.a += round(attn * max(0.0,dot(ldir, _norm0)) * lights[5*index].a);
    else lacc.rgb += round(attn * max(0.0,dot(ldir, _norm0)) * lights[5*index].rgb);
  }
  return lacc;
}

uint lit_mask(uint ctl) { return ubits(ctl, 1, 1) != 0u ? (ubits(ctl, 2, 4) | (ubits(ctl, 11, 4) << 4)) : 0u; }

VS_OUTPUT main(float3 rawpos : POSITION, float3 rawnorm0 : NORMAL0, float4 color0 : COLOR0, float4 color1 : COLOR1,
  float2 rawtex0 : TEXCOORD0,
  float2 rawtex1 : TEXCOORD1,
  float2 rawtex2 : TEXCOORD2,
  float2 rawtex3 : TEXCOORD3,
  float2 rawtex4 : TEXCOORD4,
  float2 rawtex5 : TEXCOORD5,
  float2 rawtex6 : TEXCOORD6,
  float2 rawtex7 : TEXCOORD7,
  uint4 blend_indices : BLENDINDICES, uint4 blend_indices2 : BLENDINDICES1, uint4 blend_index7 : BLENDINDICES2) {
VS_OUTPUT o;
const uint components = ub_vs[0].x, numTexGens = ub_vs[0].y, numColorChans = ub_vs[0].z;
const bool dualTex = ub_vs[0].w != 0u;
int posmtx = int(blend_indices.x);
float4 rawpos4 = float4(rawpos, 1.0);
float4 pos = float4(dot(transformmatrices[posmtx], rawpos4), dot(transformmatrices[posmtx+1], rawpos4), dot(transformmatrices[posmtx+2], rawpos4), 1);
float3 _norm0 = float3(0.0, 0.0, 0.0);
if (components & VB_HAS_NRM0) {
  int normidx = posmtx >= 32 ? (posmtx-32) : posmtx;
  float3 N0 = normalmatrices[normidx].xyz, N1 = normalmatrices[normidx+1].xyz, N2 = normalmatrices[normidx+2].xyz;
  _norm0 = normalize(float3(dot(N0, rawnorm0), dot(N1, rawnorm0), dot(N2, rawnorm0)));
}
o.pos = float4(dot(projection[0], pos), dot(projection[1], pos), dot(projection[2], pos), dot(projection[3], pos));
if (pointparams.z != 0.0) {
  uint corner = blend_index7.y;
  float2 dir = float2((corner == 2u || corner == 3u) ? 1.0 : -1.0, (corner == 3u || corner == 4u) ? -1.0 : 1.0);
  o.pos.xy += dir * pointparams.xy * o.pos.w;
}
float4 outcol[2];
outcol[0] = float4(1.0, 1.0, 1.0, 1.0); outcol[1] = outcol[0];
if (numColorChans == 0u) {
  if (components & VB_HAS_COL0) outcol[0] = color0; else outcol[0] = float4(1.0, 1.0, 1.0, 1.0);
  if (components & (VB_HAS_COL0 << 1)) outcol[1] = color1; else outcol[1] = outcol[0];
} else {
  [unroll] for (uint j = 0; j < 2u; ++j) {
    if (j < numColorChans) {
      const uint cctl = ub_vs[1][j], actl = ub_vs[1][j + 2u];
      const bool cms = (cctl & 1u) != 0u, ams = (actl & 1u) != 0u;
      const bool cen = ubits(cctl, 1, 1) != 0u, aen = ubits(actl, 1, 1) != 0u;
      float4 mat, lacc;
      if (cms) mat = lit_source(components, j, color0, color1);
      else mat = materials[j + 2u];
      if (cen) {
        if (ubits(cctl, 6, 1) != 0u) lacc = lit_source(components, j, color0, color1);
        else lacc = materials[j];
      } else {
        lacc = float4(255.0,255.0,255.0,255.0);
      }
      if (ams != cms) {
        if (ams) mat.w = lit_source(components, j, color0, color1).w;
        else mat.w = materials[j + 2u].w;
      }
      if (aen) {
        if (ubits(actl, 6, 1) != 0u) lacc.w = lit_source(components, j, color0, color1).w;
        else lacc.w = materials[j].w;
      } else {
        lacc.w = 255.0;
      }
      if (cen) {
        const uint mask = lit_mask(cctl);
        [unroll] for (uint i = 0; i < 8u; ++i)
          if (mask & (1u << i)) lacc = lit_light(lacc, i, ubits(cctl, 9, 2), ubits(cctl, 7, 2), false, pos, _norm0);
      }
      if (aen) {
        const uint mask = lit_mask(actl);
        [unroll] for (uint i = 0; i < 8u; ++i)
          if (mask & (1u << i)) lacc = lit_light(lacc, i, ubits(actl, 9, 2), ubits(actl, 7, 2), true, pos, _norm0);
      }
      int4 ilacc = int4(lacc);
      ilacc = clamp(ilacc, 0, 255);
      ilacc += ilacc >> 7;
      outcol[j] = float4((int4(mat) * ilacc) >> 8) / 255.0;
    }
  }
  if (numColorChans < 2u) {
    if (components & (VB_HAS_COL0 << 1)) outcol[1] = color1; else outcol[1] = outcol[0];
  }
}
o.colors_0 = outcol[0];
o.colors_1 = outcol[1];
float2 rawtex[8];
rawtex[0] = rawtex0; rawtex[1] = rawtex1; rawtex[2] = rawtex2; rawtex[3] = rawtex3;
rawtex[4] = rawtex4; rawtex[5] = rawtex5; rawtex[6] = rawtex6; rawtex[7] = rawtex7;
uint mtxidx[8];
mtxidx[0] = blend_indices.y; mtxidx[1] = blend_indices.z; mtxidx[2] = blend_indices.w; mtxidx[3] = blend_indices2.x;
mtxidx[4] = blend_indices2.y; mtxidx[5] = blend_indices2.z; mtxidx[6] = blend_indices2.w; mtxidx[7] = blend_index7.x;
float3 tex[8];
float4 coord = float4(0.0, 0.0, 1.0, 1.0);
[unroll] for (uint i = 0; i < 8u; ++i) {
  tex[i] = float3(0.0, 0.0, 0.0);
  if (i < numTexGens) {
    const uint info = ub_vs[2u + i / 4u][i % 4u];
    const uint sourcerow = ubits(info, 7, 5), texgentype = ubits(info, 4, 3), inputform = ubits(info, 2, 1), projection = ubits(info, 1, 1);
    coord = float4(0.0, 0.0, 1.0, 1.0);
    if (sourcerow == 0u) coord.xyz = rawpos.xyz;
    else if (sourcerow == 1u) { if (components & VB_HAS_NRM0) coord.xyz = rawnorm0.xyz; }
    else if (sourcerow >= 5u && sourcerow <= 12u && (components & (VB_HAS_UV0 << (sourcerow - 5u)))) coord.xy = rawtex[sourcerow - 5u].xy;
    if (inputform == 0u) coord.z = 1.0;
    if (texgentype == 1u) {
      tex[i].xyz = float3(coord.xy, 1.0);
    } else if (texgentype == 2u) {
      tex[i].xyz = float3(o.colors_0.x, o.colors_0.y, 1);
    } else if (texgentype == 3u) {
      tex[i].xyz = float3(o.colors_1.x, o.colors_1.y, 1);
    } else if (components & (VB_HAS_TEXMTXIDX0 << i)) {
      int tmp = int(mtxidx[i]);
      if (projection == 1u) tex[i].xyz = float3(dot(coord, transformmatrices[tmp]), dot(coord, transformmatrices[tmp+1]), dot(coord, transformmatrices[tmp+2]));
      else tex[i].xyz = float3(dot(coord, transformmatrices[tmp]), dot(coord, transformmatrices[tmp+1]), 1);
    } else {
      if (projection == 1u) tex[i].xyz = float3(dot(coord, texmatrices[3u*i]), dot(coord, texmatrices[3u*i+1u]), dot(coord, texmatrices[3u*i+2u]));
      else tex[i].xyz = float3(dot(coord, texmatrices[3u*i]), dot(coord, texmatrices[3u*i+1u]), 1);
    }
    if (texgentype == 0u) {
      if (projection == 1u) {
        if(tex[i].z == 0.0f)
          tex[i].xy = clamp(tex[i].xy, float2(-2.0f, -2.0f), float2(2.0f, 2.0f));
      }
      if (dualTex) {
        const uint post = ub_vs[4u + i / 4u][i % 4u];
        const uint postidx = post & 0x3Fu;
        float4 P0 = posttransformmatrices[postidx & 0x3fu];
        float4 P1 = posttransformmatrices[(postidx + 1u) & 0x3fu];
        float4 P2 = posttransformmatrices[(postidx + 2u) & 0x3fu];
        if (ubits(post, 8, 1) != 0u) tex[i].xyz = normalize(tex[i].xyz);
        tex[i].xyz = float3(dot(P0.xyz, tex[i].xyz) + P0.w, dot(P1.xyz, tex[i].xyz) + P1.w, dot(P2.xyz, tex[i].xyz) + P2.w);
      }
    }
  }
}
o.tex0 = tex[0]; o.tex1 = tex[1]; o.tex2 = tex[2]; o.tex3 = tex[3];
o.tex4 = tex[4]; o.tex5 = tex[5]; o.tex6 = tex[6]; o.tex7 = tex[7];
o.clipPos = float4(pos.x,pos.y,o.pos.z,o.pos.w);
o.pos.z = o.pos.w * depthparams.x - o.pos.z * depthparams.y;
o.pos.xy *= sign(depthparams.zw * float2(-1.0, 1.0));
o.pos.xy = o.pos.xy + o.pos.w * depthparams.zw;
if (o.pos.w == 1.0)
{
	o.pos.xy = round(o.pos.xy * viewparams.xy) * viewparams.zw;
}
return o;
}
)";

// ---------------------------------------------------------------- pixel shader
const char* kPixelHead = R"(
#define wu int
#define wu2 int2
#define wu3 int3
#define wu4 int4
int4 CHK_O_U8(int4 x) { return x & 255; }
#define BOR(x, n) ((x) | (n))
#define BSHR(x, n) ((x) >> (n))
int2 BSH(int2 x, int n) { if(n >= 0) return x >> n; n = -n; return x << n; }
int remainder(int x, int y) { return x & (y - 1); }
int idot(int3 x, int3 y) { int3 tmp = x * y; return tmp.x + tmp.y + tmp.z; }
int idot(int4 x, int4 y) { int4 tmp = x * y; return tmp.x + tmp.y + tmp.z + tmp.w; }
SamplerState samp[8] : register(s0);
Texture2D Tex[8] : register(t0);
cbuffer PSBlock : register(b1) {
int4 colors[4];
int4 kcolors[4];
int4 alpharef;
float4 texdims[8];
int4 zbias[2];
int4 indtexscale[2];
int4 indtexmtx[6];
int4 fogcolor;
int4 fogi;
float4 fogf[2];
float4 zslope;
int4 flags;
float4 efbscale;
};
)";

const char* kPixelBody = R"(
// Direct3D 11's compiler (fxc, no __SHADER_TARGET_MAJOR) takes no texture sample inside a real loop:
// the stage fetch loop is unrolled there. DXC (shader model 6: Vulkan's SPIR-V) gets a real loop. The
// map is picked by (uniform) branches on both, never Tex[m]: indexing an image array with a variable
// is an optional Vulkan feature (shaderSampledImageArrayDynamicIndexing) old drivers may lack. The TEV
// loop samples nothing and is a real loop on both.
#if defined(__SHADER_TARGET_MAJOR) && __SHADER_TARGET_MAJOR >= 6
#define FETCH_LOOP [loop]
#else
#define FETCH_LOOP [unroll]
#endif
// sample_texture: texture map m at coords (texels times 128).
int4 sample_map(uint m, float2 c) {
  float4 r;
  [branch] if (m == 0u) r = Tex[0].Sample(samp[0], c * texdims[0].xy);
  else if (m == 1u) r = Tex[1].Sample(samp[1], c * texdims[1].xy);
  else if (m == 2u) r = Tex[2].Sample(samp[2], c * texdims[2].xy);
  else if (m == 3u) r = Tex[3].Sample(samp[3], c * texdims[3].xy);
  else if (m == 4u) r = Tex[4].Sample(samp[4], c * texdims[4].xy);
  else if (m == 5u) r = Tex[5].Sample(samp[5], c * texdims[5].xy);
  else if (m == 6u) r = Tex[6].Sample(samp[6], c * texdims[6].xy);
  else r = Tex[7].Sample(samp[7], c * texdims[7].xy);
  return int4(round(r * 255.0));
}
// A swap table (konst select's bits 0-3 of entries 2t and 2t+1): which component goes to r, g, b, a.
int4 swap_table(int4 v, uint t) {
  const uint k0 = ub_ref[2u * t].y, k1 = ub_ref[2u * t + 1u].y;
  int4 o;
  o.x = v[ubits(k0, 0, 2)]; o.y = v[ubits(k0, 2, 2)]; o.z = v[ubits(k1, 0, 2)]; o.w = v[ubits(k1, 2, 2)];
  return o;
}
// cInput / aInput: R[0] prev, R[1] c0, R[2] c1, R[3] c2.
int3 c_input(uint i, int4 R[4], int4 tex_t, int4 ras_t, int4 konst_t) {
  if (i < 8u) { int4 v = R[i >> 1]; return (i & 1u) ? v.aaa : v.rgb; }
  if (i == 8u) return tex_t.rgb;
  if (i == 9u) return tex_t.aaa;
  if (i == 10u) return ras_t.rgb;
  if (i == 11u) return ras_t.aaa;
  if (i == 12u) return int3(255,255,255);
  if (i == 13u) return int3(128,128,128);
  if (i == 14u) return konst_t.rgb;
  return int3(0,0,0);
}
int a_input(uint i, int4 R[4], int4 tex_t, int4 ras_t, int4 konst_t) {
  if (i < 4u) return R[i].a;
  if (i == 4u) return tex_t.a;
  if (i == 5u) return ras_t.a;
  if (i == 6u) return konst_t.a;
  return 0;
}
// write_tev_regular, its shortcut forms being the same integers as the general one.
int4 tev_regular(int4 tin_a, int4 tin_b, int4 tin_c, int4 tin_d, uint bias, uint op, uint shift, bool alpha) {
  const int L = shift == 1u ? 1 : (shift == 2u ? 2 : 0);
  const int Rs = shift == 3u ? 1 : 0;
  const int biasv = bias == 1u ? 128 : (bias == 2u ? -128 : 0);
  const uint lbi = 2u * op + (((shift == 3u) == alpha) ? 1u : 0u);
  const int lb = lbi == 1u ? 128 : (lbi == 3u ? 127 : 0);
  int4 lerp = (((((tin_a << 8) + (tin_b - tin_a) * tin_c) << L) + lb) >> 8);
  int4 d = ((tin_d + biasv) << L);
  return (op != 0u ? (d - lerp) : (d + lerp)) >> Rs;
}
int3 tev_compare_rgb(int4 tin_a, int4 tin_b, int4 tin_c, int4 tin_d, uint cmp) {
  int3 c16 = int3(1,256,0), c24 = int3(1,256,256*256);
  int3 r;
  if (cmp == 0u) r = ((tin_a.r > tin_b.r) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 1u) r = ((tin_a.r == tin_b.r) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 2u) r = ((idot(tin_a.rgb, c16) >  idot(tin_b.rgb, c16)) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 3u) r = ((idot(tin_a.rgb, c16) == idot(tin_b.rgb, c16)) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 4u) r = ((idot(tin_a.rgb, c24) >  idot(tin_b.rgb, c24)) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 5u) r = ((idot(tin_a.rgb, c24) == idot(tin_b.rgb, c24)) ? tin_c.rgb : int3(0,0,0));
  else if (cmp == 6u) r = (max(int3(sign(tin_a.rgb - tin_b.rgb - 0.5)), int3(0,0,0)) * tin_c.rgb);
  else r = ((int3(1,1,1) - sign(abs(tin_a.rgb - tin_b.rgb))) * tin_c.rgb);
  return tin_d.rgb + r;
}
int tev_compare_a(int4 tin_a, int4 tin_b, int4 tin_c, int4 tin_d, uint cmp) {
  int3 c16 = int3(1,256,0), c24 = int3(1,256,256*256);
  int r;
  if (cmp == 0u) r = ((tin_a.r > tin_b.r) ? tin_c.a : 0);
  else if (cmp == 1u) r = ((tin_a.r == tin_b.r) ? tin_c.a : 0);
  else if (cmp == 2u) r = ((idot(tin_a.rgb, c16) >  idot(tin_b.rgb, c16)) ? tin_c.a : 0);
  else if (cmp == 3u) r = ((idot(tin_a.rgb, c16) == idot(tin_b.rgb, c16)) ? tin_c.a : 0);
  else if (cmp == 4u) r = ((idot(tin_a.rgb, c24) >  idot(tin_b.rgb, c24)) ? tin_c.a : 0);
  else if (cmp == 5u) r = ((idot(tin_a.rgb, c24) == idot(tin_b.rgb, c24)) ? tin_c.a : 0);
  else if (cmp == 6u) r = ((tin_a.a  > tin_b.a) ? tin_c.a : 0);
  else r = ((tin_a.a == tin_b.a) ? tin_c.a : 0);
  return tin_d.a + r;
}
bool alpha_func(uint f, int a, int ref) {
  if (f == 0u) return false;
  if (f == 1u) return a < ref;
  if (f == 2u) return a == ref;
  if (f == 3u) return a <= ref;
  if (f == 4u) return a > ref;
  if (f == 5u) return a != ref;
  if (f == 6u) return a >= ref;
  return true;
}
bool c_uses(uint cc, uint v) { return ubits(cc, 12, 4) == v || ubits(cc, 8, 4) == v || ubits(cc, 4, 4) == v || ubits(cc, 0, 4) == v; }
bool a_uses(uint ac, uint v) { return ubits(ac, 13, 3) == v || ubits(ac, 10, 3) == v || ubits(ac, 7, 3) == v || ubits(ac, 4, 3) == v; }

void main(out float4 ocol0 : SV_Target0, in float4 rawpos : SV_Position, in float4 colors_0 : COLOR0, in float4 colors_1 : COLOR1
#ifdef UBER_DEPTH
  , out float odepth : SV_Depth
#endif
  , in float3 uv0 : TEXCOORD0, in float3 uv1 : TEXCOORD1, in float3 uv2 : TEXCOORD2, in float3 uv3 : TEXCOORD3
  , in float3 uv4 : TEXCOORD4, in float3 uv5 : TEXCOORD5, in float3 uv6 : TEXCOORD6, in float3 uv7 : TEXCOORD7
  , in float4 clipPos : TEXCOORD8) {
const uint genmode = ub_ps[0].x;
const uint numStages = ubits(genmode, 10, 4) + 1u;
const uint numTexgen = ub_ps[0].y;
const uint numindStages = ubits(genmode, 16, 3);
const uint at = ub_ps[0].w;
const uint ztex2 = ub_ps[1].x, fogparam3 = ub_ps[1].y, fogrange = ub_ps[1].z, zcontrol = ub_ps[1].w, zmode = ub_ps[2].x;
const bool ztest = (zmode & 1u) != 0u;
const bool early_ztest = ubits(zcontrol, 6, 1) != 0u && ztest;
const uint ztex_op = ubits(ztex2, 2, 2);
const bool texture_depth = ztex_op != 0u && ztest && !early_ztest;
const uint fog_fsel = ubits(fogparam3, 21, 3), fog_proj = ubits(fogparam3, 20, 1);
const bool fog_range = ubits(fogrange, 10, 1) != 0u;

int4 R[4];
R[0] = colors[0]; R[1] = colors[1]; R[2] = colors[2]; R[3] = colors[3];
int4 tex_ta[16];
int4 tex_t = int4(0,0,0,0), ras_t = int4(0,0,0,0), konst_t = int4(0,0,0,0);
int a_bump = 0;
int3 tevcoord = int3(0,0,0);
int2 wrappedcoord = int2(0,0), t_coord = int2(0,0);
int4 tin_a = int4(0,0,0,0), tin_b = int4(0,0,0,0), tin_c = int4(0,0,0,0), tin_d = int4(0,0,0,0);

float3 uv[8];
uv[0] = uv0; uv[1] = uv1; uv[2] = uv2; uv[3] = uv3; uv[4] = uv4; uv[5] = uv5; uv[6] = uv6; uv[7] = uv7;
if (numTexgen == 0u) uv[0] = float3(0.0,0.0,0.0);
[unroll] for (uint i = 0; i < 8u; ++i) {
  if (i < numTexgen) {
    uv[i].xy = uv[i].xy / ((uv[i].z == 0.0) ? 2.0 : uv[i].z);
    uv[i].xy = trunc(uv[i].xy * texdims[i].zw);
  }
}

// indirect stage lookups
uint indUsed = 0u;
[unroll] for (uint s = 0; s < 16u; ++s) {
  if (s < numStages) {
    const uint ind = ub_env[s].z;
    const bool active = ubits(ind, 7, 2) != 0u || ubits(ind, 9, 4) != 0u;
    const uint bt = ubits(ind, 0, 2);
    if (active && bt < numindStages) indUsed |= 1u << bt;
  }
}
int3 indtex[4];
[unroll] for (uint k = 0; k < 4u; ++k) {
  indtex[k] = int3(0,0,0);
  if (k < numindStages && (indUsed & (1u << k)) != 0u) {
    const uint iref = ub_ps[0].z;
    const uint texcoord = ubits(iref, 6u * k + 3u, 3), texmap = ubits(iref, 6u * k, 3);
    if (texcoord < numTexgen) t_coord = BSHR(wu2(uv[texcoord].xy) , (k & 1u) ? indtexscale[k / 2u].zw : indtexscale[k / 2u].xy);
    else t_coord = wu2(0,0);
    indtex[k] = sample_map(texmap, float2(t_coord)).abg;
  }
}
)"  // split in two: MSVC takes at most 16380 characters in one string literal (C2026)
R"(
// fetch stage textures
static const int wrapStart[8] = {0, 256*128, 128*128, 64*128, 32*128, 16*128, 1, 1};
[unroll] for (uint n0 = 0; n0 < 16u; ++n0) tex_ta[n0] = int4(255,255,255,255);
FETCH_LOOP for (uint n = 0; n < 16u; ++n) {
  if (n < numStages) {
    const uint tref = ub_ref[n / 2u].x;
    uint texcoord = ubits(tref, (n & 1u) ? 15 : 3, 3);
    const bool hasTexCoord = texcoord < numTexgen;
    if (!hasTexCoord) texcoord = 0u;
    const uint ind = ub_env[n].z;
    const bool hasInd = ubits(ind, 0, 2) < numindStages && (ubits(ind, 7, 2) != 0u || ubits(ind, 9, 4) != 0u);
    const uint cc = ub_env[n].x, ac = ub_env[n].y;
    const bool texEnable = ubits(tref, (n & 1u) ? 18 : 6, 1) != 0u &&
        (c_uses(cc, 8u) || c_uses(cc, 9u) || a_uses(ac, 4u) || (ztex_op != 0u && n + 1u == numStages));
    if (hasInd) {
      const uint bt = ubits(ind, 0, 2), fmt = ubits(ind, 2, 2), bias = ubits(ind, 4, 3), bs = ubits(ind, 7, 2), mid = ubits(ind, 9, 4);
      const uint sw = ubits(ind, 13, 3), tw = ubits(ind, 16, 3), addprev = ubits(ind, 20, 1);
      const int3 it = indtex[bt];
      if (bs != 0u) {
        const int mask = fmt == 1u ? 224 : (fmt == 2u ? 240 : 248);
        a_bump = (bs == 1u ? it.x : (bs == 2u ? it.y : it.z)) & mask;
      }
      wu2 indtevtrans = wu2(0,0);
      if (mid != 0u) {
        const int fmask = fmt == 0u ? 255 : (fmt == 1u ? 31 : (fmt == 2u ? 15 : 7));
        wu3 indtevcrd = it & fmask;
        const int add = fmt == 0u ? -128 : 1;
        if (bias & 1u) indtevcrd.x += add;
        if (bias & 2u) indtevcrd.y += add;
        if (bias & 4u) indtevcrd.z += add;
        if (mid >= 1u && mid <= 3u) {
          const uint m = 2u * (mid - 1u);
          indtevtrans = wu2(idot(indtexmtx[m].xyz, indtevcrd), idot(indtexmtx[m + 1u].xyz, indtevcrd));
          indtevtrans = BSHR(indtevtrans, wu(3));
          indtevtrans = BSH(indtevtrans, indtexmtx[m].w);
        } else if (mid >= 5u && mid <= 7u && hasTexCoord) {
          const uint m = 2u * (mid - 5u);
          indtevtrans = wu2(uv[texcoord].xy * indtevcrd.xx);
          indtevtrans = BSHR(indtevtrans, wu(8));
          indtevtrans = BSH(indtevtrans, indtexmtx[m].w);
        } else if (mid >= 9u && mid <= 11u && hasTexCoord) {
          const uint m = 2u * (mid - 9u);
          indtevtrans = wu2(uv[texcoord].xy * indtevcrd.yy);
          indtevtrans = BSHR(indtevtrans, wu(8));
          indtevtrans = BSH(indtevtrans, indtexmtx[m].w);
        }
      }
      if (sw == 0u) wrappedcoord.x = wu(uv[texcoord].x);
      else if (sw == 6u) wrappedcoord.x = wu(0);
      else wrappedcoord.x = remainder(wu(uv[texcoord].x), wrapStart[sw]);
      if (tw == 0u) wrappedcoord.y = wu(uv[texcoord].y);
      else if (tw == 6u) wrappedcoord.y = wu(0);
      else wrappedcoord.y = remainder(wu(uv[texcoord].y), wrapStart[tw]);
      if (addprev != 0u) tevcoord.xy += wrappedcoord + indtevtrans;
      else tevcoord.xy = wrappedcoord + indtevtrans;
      tevcoord.xy = (tevcoord.xy << 8) >> 8;
    }
    if (texEnable) {
      if (!hasInd) {
        if (hasTexCoord) tevcoord.xy = wu2(uv[texcoord].xy);
        else tevcoord.xy = wu2(0,0);
      }
      float2 stagecoord = float2(tevcoord.xy);
      tex_ta[n] = sample_map(ubits(tref, (n & 1u) ? 12 : 0, 3), stagecoord);
    }
  }
}
float4 col0 = colors_0;
float4 col1 = colors_1;
clipPos = float4(rawpos.x, rawpos.y, clipPos.z, clipPos.w);

// TEV stages. ovf: RegState's overflow flags, per input (cInput's numbering, aInput's through aInputSource).
bool ovf[16];
ovf[0] = true; ovf[1] = true; ovf[2] = true; ovf[3] = true; ovf[4] = true; ovf[5] = true; ovf[6] = true; ovf[7] = true;
ovf[8] = false; ovf[9] = false; ovf[10] = true; ovf[11] = true; ovf[12] = false; ovf[13] = false; ovf[14] = true; ovf[15] = false;
static const uint aInputSource[8] = {1u, 3u, 5u, 7u, 9u, 11u, 14u, 15u};
static const int kselTable[8] = {255, 223, 191, 159, 128, 96, 64, 32};
bool ras0 = false, ras1 = false;
[loop] for (uint n2 = 0; n2 < numStages; ++n2) {
  {
    const uint cc = ub_env[n2].x, ac = ub_env[n2].y, tref = ub_ref[n2 / 2u].x;
    const uint cd = ubits(cc, 0, 4), ccc = ubits(cc, 4, 4), cb = ubits(cc, 8, 4), ca = ubits(cc, 12, 4);
    const uint cbias = ubits(cc, 16, 2), cop = ubits(cc, 18, 1), cclamp = ubits(cc, 19, 1), cshift = ubits(cc, 20, 2), cdest = ubits(cc, 22, 2);
    const uint rswap = ubits(ac, 0, 2), tswap = ubits(ac, 2, 2);
    const uint ad = ubits(ac, 4, 3), acc = ubits(ac, 7, 3), ab = ubits(ac, 10, 3), aa = ubits(ac, 13, 3);
    const uint abias = ubits(ac, 16, 2), aop = ubits(ac, 18, 1), aclamp = ubits(ac, 19, 1), ashift = ubits(ac, 20, 2), adest = ubits(ac, 22, 2);
    if (c_uses(cc, 11u) || c_uses(cc, 10u) || a_uses(ac, 5u)) {
      const uint rasindex = ubits(tref, (n2 & 1u) ? 19 : 7, 3);
      if (rasindex == 0u && !ras0) { col0 = round(col0 * 255.0); ras0 = true; }
      if (rasindex == 1u && !ras1) { col1 = round(col1 * 255.0); ras1 = true; }
      int4 rv = int4(0,0,0,0);
      if (rasindex == 0u) rv = int4(col0);
      else if (rasindex == 1u) rv = int4(col1);
      else if (rasindex == 5u) rv = int4(a_bump,a_bump,a_bump,a_bump);
      else if (rasindex == 6u) rv = (int4(1,1,1,1)*(a_bump | (a_bump >> 5)));
      ras_t = swap_table(rv, rswap);
      ovf[10] = rasindex < 2u; ovf[11] = rasindex < 2u;
    }
    tex_t = swap_table(tex_ta[n2], tswap);
    if (c_uses(cc, 14u) || a_uses(ac, 6u)) {
      const uint ks = ub_ref[n2 / 2u].y;
      const uint kc = ubits(ks, (n2 & 1u) ? 14 : 4, 5), ka = ubits(ks, (n2 & 1u) ? 19 : 9, 5);
      int3 kcv;
      if (kc < 8u) kcv = int3(kselTable[kc], kselTable[kc], kselTable[kc]);
      else if (kc < 12u) kcv = int3(0,0,0);
      else {
        const int4 k = kcolors[(kc - 12u) & 3u];
        const uint form = (kc - 12u) >> 2;
        kcv = form == 0u ? k.rgb : (form == 1u ? k.rrr : (form == 2u ? k.ggg : (form == 3u ? k.bbb : k.aaa)));
      }
      int kav;
      if (ka < 8u) kav = kselTable[ka];
      else if (ka < 16u) kav = 0;
      else kav = kcolors[(ka - 16u) & 3u][(ka - 16u) >> 2];
      konst_t = wu4(kcv, kav);
      ovf[14] = kc > 11u || ka > 15u;
    }
    tin_a = wu4(c_input(ca, R, tex_t, ras_t, konst_t), a_input(aa, R, tex_t, ras_t, konst_t));
    if (ovf[ca] || ovf[aInputSource[aa]]) tin_a = CHK_O_U8(tin_a);
    tin_b = wu4(c_input(cb, R, tex_t, ras_t, konst_t), a_input(ab, R, tex_t, ras_t, konst_t));
    if (ovf[cb] || ovf[aInputSource[ab]]) tin_b = CHK_O_U8(tin_b);
    tin_c = wu4(c_input(ccc, R, tex_t, ras_t, konst_t), a_input(acc, R, tex_t, ras_t, konst_t));
    if (ovf[ccc] || ovf[aInputSource[acc]]) tin_c = CHK_O_U8(tin_c);
    if (ccc != 15u && cbias != 3u) tin_c.rgb = tin_c.rgb + BSHR(tin_c.rgb, 7);
    if (acc != 7u && abias != 3u) tin_c.a = tin_c.a + BSHR(tin_c.a, 7);
    tin_d = wu4(c_input(cd, R, tex_t, ras_t, konst_t), a_input(ad, R, tex_t, ras_t, konst_t));
    ovf[2u * cdest] = cclamp == 0u;
    ovf[2u * adest + 1u] = aclamp == 0u;
    int3 cres;
    if (cbias != 3u) cres = tev_regular(tin_a, tin_b, tin_c, tin_d, cbias, cop, cshift, false).rgb;
    else cres = tev_compare_rgb(tin_a, tin_b, tin_c, tin_d, (cshift << 1) | cop);
    R[cdest].rgb = cclamp != 0u ? clamp(cres, wu(0), wu(255)) : clamp(cres, wu(-1024), wu(1023));
    int ares;
    if (abias != 3u) ares = tev_regular(tin_a, tin_b, tin_c, tin_d, abias, aop, ashift, true).a;
    else ares = tev_compare_a(tin_a, tin_b, tin_c, tin_d, (ashift << 1) | aop);
    R[adest].a = aclamp != 0u ? clamp(ares, wu(0), wu(255)) : clamp(ares, wu(-1024), wu(1023));
  }
}
{
  const uint lastC = ubits(ub_env[numStages - 1u].x, 22, 2), lastA = ubits(ub_env[numStages - 1u].y, 22, 2);
  if (lastC != 0u) R[0].rgb = R[lastC].rgb;
  if (lastA != 0u) R[0].a = R[lastA].a;
  if (ovf[2u * lastC] || ovf[2u * lastA + 1u]) R[0] = CHK_O_U8(R[0]);
}
int4 prev = R[0];

{
  const uint comp0 = ubits(at, 16, 3), comp1 = ubits(at, 19, 3), logic = ubits(at, 22, 2);
  const bool t0 = alpha_func(comp0, prev.a, alpharef.r), t1 = alpha_func(comp1, prev.a, alpharef.g);
  const bool passed = logic == 0u ? (t0 && t1) : (logic == 1u ? (t0 || t1) : (logic == 2u ? (t0 != t1) : (t0 == t1)));
  if (!passed) {
    ocol0 = float4(0.0,0.0,0.0,0.0);
#ifdef UBER_DEPTH
    odepth = rawpos.z;
#endif
    discard;
  }
}
wu zCoord = wu(round((1.0 - rawpos.z) * 16777216.0));
zCoord = clamp(zCoord, 0, 0xFFFFFF);
if (ztex_op != 0u && (texture_depth || fog_fsel != 0u)) {
  zCoord = (idot(zbias[0], tex_ta[numStages - 1u]) + zbias[1].w + (ztex_op == 1u ? zCoord : 0)) & 0xFFFFFF;
}
#ifdef UBER_DEPTH
odepth = texture_depth ? 1.0 - float(zCoord) / 16777216.0 : rawpos.z;
#endif
if (fog_fsel != 0u) {
  float ze;
  if (fog_proj == 0u) ze = (fogf[1].x * 16777216.0) / float(fogi.y - (zCoord >> fogi.w));
  else ze = fogf[1].x * (float(zCoord) / 16777216.0);
  if (fog_range) {
    float x_adjust = (2.0 * (clipPos.x / fogf[0].y)) - 1.0 - fogf[0].x;
    x_adjust = sqrt(x_adjust * x_adjust + fogf[0].z * fogf[0].z) / fogf[0].z;
    ze *= x_adjust;
  }
  float fog = clamp(ze - fogf[1].z, 0.0, 1.0);
  if (fog_fsel == 4u) fog = 1.0 - exp2(-8.0 * fog);
  else if (fog_fsel == 5u) fog = 1.0 - exp2(-8.0 * fog * fog);
  else if (fog_fsel == 6u) fog = exp2(-8.0 * (1.0 - fog));
  else if (fog_fsel == 7u) { fog = 1.0 - fog;
     fog = exp2(-8.0 * fog * fog); }
  wu ifog = wu(round(fog * 256.0));
  prev.rgb = BSHR(prev.rgb * (wu(256) - ifog) + fogcolor.rgb * ifog, wu(8));
}
ocol0 = float4(prev) / 255.0;
}
)";

}  // namespace

const std::string& uber_vertex_shader() {
  static const std::string s = std::string(kUberBlock) + kVertex;
  return s;
}

const std::string& uber_pixel_shader(bool depth_out) {
  static const std::string plain = std::string(kPixelHead) + kUberBlock + kPixelBody;
  static const std::string depth = std::string("#define UBER_DEPTH 1\n") + kPixelHead + kUberBlock + kPixelBody;
  return depth_out ? depth : plain;
}

}  // namespace gx
