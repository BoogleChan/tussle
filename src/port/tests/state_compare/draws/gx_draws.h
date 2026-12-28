/* Reads a stream of GX commands and lists every draw with what it is drawn with. Shared by the recorder in the
 * game library (gx_recorder.c) and the preview's runner (../probe.cpp), so both sides are read by the same code.
 * Plain C, also valid C++. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef GX_DRAWS_H
#define GX_DRAWS_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One draw, as written to the file (little-endian, 4-byte fields; compare_draws.py has the same list). */
typedef struct GxdDraw {
    int32_t frame;
    uint32_t order, pass;     /* its place in the frame; EFB copies before it */
    uint32_t who;             /* BP 0xFF: the preview's label (0 in the game) */
    uint32_t prim, count, direct;
    uint32_t key;             /* the draw's own bytes (indexed), the same on both sides for the same mesh; 0 when direct */
    float box[6];             /* its vertices in view space: least and greatest x, y, z */
    float centre[3];
    float proj[7], view[6];
    uint32_t tex_count, tex[4], tex_size[4];   /* what the TEV's textures hold (a hash; 1: a copy of the picture), w << 16 | h */
    uint32_t tex_addr[4], tex_mode[4];
    float uv[4][2];           /* the mean texture coordinate of each */
    uint32_t gen, stage[8][4], swap[4];   /* BP 0x00; the first 8 TEV stages: colour, alpha, order (bits 0-2 the place in tex[]), konst choice */
    uint32_t color[4], konst[4];   /* RGBA, 8 bits each as the registers' low bytes */
    uint32_t blend, zmode, alpha, fog;
    uint32_t amb[2], mat[2], chan[4];
    uint32_t light_mask, light_color[8];
    float light_pos[8][3], light_att[8][6];
    uint32_t vcolor;          /* the first vertex's colour bytes */
} GxdDraw;

typedef const uint8_t* (*GxdMem)(uint32_t phys, uint32_t size);

typedef struct Gxd {
    GxdMem mem;
    FILE* out;
    int on;                   /* write this frame's draws */
    int32_t frame;
    uint32_t order, pass, unknown;
    uint32_t cp[256], bp[256], bpmask;
    uint32_t xf[0x1100];
    uint32_t reg[4][2], konst[4][2];
    uint32_t copies[64], ncopies;
    uint8_t* carry; size_t have, cap;
} Gxd;

static uint32_t gxd_b32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float gxd_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t gxd_hash(const uint8_t* p, size_t n, uint32_t h) {
    size_t i;
    for (i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
    return h ? h : 2;
}
static uint32_t gxd_bits(uint32_t v, int at, int n) { return v >> at & ((1u << n) - 1); }

/* The bytes of each vertex attribute, in order; returns the size of a vertex. at[0] PNMTXIDX, [1..8] TEXMTX, [9] pos,
 * [10] normal, [11] [12] colours, [13..20] texture coordinates. */
static uint32_t gxd_vertex(const uint32_t* cp, int vat, uint32_t at[21], uint32_t desc[21]) {
    static const uint32_t comp[8] = {1, 1, 2, 2, 4, 4, 4, 4}, col[8] = {2, 3, 4, 2, 3, 4, 4, 4};
    const uint32_t lo = cp[0x50], hi = cp[0x60], a = cp[0x70 + vat], b = cp[0x80 + vat], c = cp[0x90 + vat];
    uint32_t n = 0, i;
    for (i = 0; i < 9; ++i) { desc[i] = lo >> i & 1; at[i] = n; n += desc[i]; }
#define GXD_SIZE(d, direct) ((d) == 0 ? 0u : (d) == 1 ? (direct) : (d) - 1)
    desc[9] = gxd_bits(lo, 9, 2); at[9] = n; n += GXD_SIZE(desc[9], ((a & 1) ? 3 : 2) * comp[gxd_bits(a, 1, 3)]);
    desc[10] = gxd_bits(lo, 11, 2); at[10] = n;
    { const uint32_t nbt = a >> 9 & 1, three = a >> 31;
      n += desc[10] == 1 ? (nbt ? 9 : 3) * comp[gxd_bits(a, 10, 3)] : desc[10] ? (desc[10] - 1) * (nbt && three ? 3 : 1) : 0; }
    desc[11] = gxd_bits(lo, 13, 2); at[11] = n; n += GXD_SIZE(desc[11], col[gxd_bits(a, 14, 3)]);
    desc[12] = gxd_bits(lo, 15, 2); at[12] = n; n += GXD_SIZE(desc[12], col[gxd_bits(a, 18, 3)]);
    for (i = 0; i < 8; ++i) {
        uint32_t two, fmt;
        switch (i) {
        case 0: two = a >> 21 & 1; fmt = gxd_bits(a, 22, 3); break;
        case 1: two = b & 1; fmt = gxd_bits(b, 1, 3); break;
        case 2: two = b >> 9 & 1; fmt = gxd_bits(b, 10, 3); break;
        case 3: two = b >> 18 & 1; fmt = gxd_bits(b, 19, 3); break;
        case 4: two = b >> 27 & 1; fmt = gxd_bits(b, 28, 3); break;
        case 5: two = c >> 5 & 1; fmt = gxd_bits(c, 6, 3); break;
        case 6: two = c >> 14 & 1; fmt = gxd_bits(c, 15, 3); break;
        default: two = c >> 23 & 1; fmt = gxd_bits(c, 24, 3); break;
        }
        desc[13 + i] = gxd_bits(hi, 2 * (int)i, 2); at[13 + i] = n;
        n += GXD_SIZE(desc[13 + i], (two ? 2 : 1) * comp[fmt]);
    }
#undef GXD_SIZE
    return n;
}

/* A vertex attribute's numbers (n of them), wherever they are. */
static int gxd_get(Gxd* g, const uint8_t* q, uint32_t desc, int array, uint32_t fmt, uint32_t frac, uint32_t n, float* x) {
    static const uint32_t comp[8] = {1, 1, 2, 2, 4, 4, 4, 4};
    const float s = 1.0f / (float)(1u << frac);
    uint32_t i;
    if (!desc) return 0;
    if (desc != 1) {
        const uint32_t idx = desc == 2 ? q[0] : (uint32_t)q[0] << 8 | q[1];
        q = g->mem((g->cp[0xA0 + array] & 0x3FFFFFFF) + idx * (g->cp[0xB0 + array] & 0xFF), n * comp[fmt]);
        if (!q) return 0;
    }
    for (i = 0; i < n; ++i) switch (fmt) {
        case 0: x[i] = q[i] * s; break;
        case 1: x[i] = (int8_t)q[i] * s; break;
        case 2: x[i] = (uint16_t)(q[2 * i] << 8 | q[2 * i + 1]) * s; break;
        case 3: x[i] = (int16_t)(q[2 * i] << 8 | q[2 * i + 1]) * s; break;
        default: x[i] = gxd_f(gxd_b32(q + 4 * i)); break;
    }
    return 1;
}
/* The mean texture coordinate `c` of a draw, through its generator's matrices. */
static void gxd_uv(Gxd* g, const uint8_t* v, uint32_t vat, uint32_t count, uint32_t vs, const uint32_t at[21], const uint32_t desc[21], uint32_t c, float out[2]) {
    const uint32_t info = g->xf[0x1040 + c], src = info >> 7 & 31, a = g->cp[0x70 + vat], b = g->cp[0x80 + vat], cc = g->cp[0x90 + vat];
    const uint32_t m0 = c < 4 ? g->cp[0x30] >> (6 + 6 * c) & 0x3F : g->cp[0x40] >> (6 * (c - 4)) & 0x3F;
    double sum[2] = {0, 0}; uint32_t k, i, got = 0;
    if (info >> 4 & 7) return;   /* made from a light or a colour */
    for (k = 0; k < count; ++k, v += vs) {
        float in[4] = {0, 0, 1, 1}, o[3] = {0, 0, 1};
        const uint32_t m = (desc[1 + c] ? v[at[1 + c]] & 0x3F : m0) * 4;
        if (src == 0) { in[2] = 0; if (!gxd_get(g, v + at[9], desc[9], 0, a >> 1 & 7, a >> 4 & 31, (a & 1) ? 3 : 2, in)) continue; }
        else if (src == 1) { const uint32_t nf = a >> 10 & 7; if (!gxd_get(g, v + at[10], desc[10], 1, nf, nf == 1 ? 6 : nf == 3 ? 14 : 0, 3, in)) continue; }
        else if (src >= 5 && src < 13) {
            const uint32_t t = src - 5; uint32_t f, two;
            switch (t) {
            case 0: f = a >> 22 & 7 | (a >> 25 & 31) << 3; two = a >> 21 & 1; break;
            case 1: f = b & 0xFF; two = f & 1; f >>= 1; f = (f & 7) | (b >> 4 & 31) << 3; break;
            case 2: two = b >> 9 & 1; f = (b >> 10 & 7) | (b >> 13 & 31) << 3; break;
            case 3: two = b >> 18 & 1; f = (b >> 19 & 7) | (b >> 22 & 31) << 3; break;
            case 4: two = b >> 27 & 1; f = (b >> 28 & 7) | (cc & 31) << 3; break;
            case 5: two = cc >> 5 & 1; f = (cc >> 6 & 7) | (cc >> 9 & 31) << 3; break;
            case 6: two = cc >> 14 & 1; f = (cc >> 15 & 7) | (cc >> 18 & 31) << 3; break;
            default: two = cc >> 23 & 1; f = (cc >> 24 & 7) | (cc >> 27 & 31) << 3; break;
            }
            if (!gxd_get(g, v + at[13 + t], desc[13 + t], 4 + (int)t, f & 7, f >> 3, two ? 2 : 1, in)) continue;
        } else return;
        for (i = 0; i < ((info >> 1 & 1) ? 3u : 2u); ++i) {
            const uint32_t* r = &g->xf[(m + 4 * i) & 0xFF];
            o[i] = gxd_f(r[0]) * in[0] + gxd_f(r[1]) * in[1] + gxd_f(r[2]) * in[2] + gxd_f(r[3]) * in[3];
        }
        if (g->xf[0x1012] & 1) {
            const uint32_t d = g->xf[0x1050 + c]; float q[3];
            if (d >> 8 & 1) { const float n = o[0] * o[0] + o[1] * o[1] + o[2] * o[2]; if (n > 0) { float s = 1, z; for (i = 0; i < 30; ++i) s = 0.5f * (s + n / s); z = 1 / s; o[0] *= z; o[1] *= z; o[2] *= z; } }
            for (i = 0; i < 3; ++i) { const uint32_t* r = &g->xf[0x500 + (((d & 63) + i) & 63) * 4]; q[i] = gxd_f(r[0]) * o[0] + gxd_f(r[1]) * o[1] + gxd_f(r[2]) * o[2] + gxd_f(r[3]); }
            o[0] = q[0]; o[1] = q[1]; o[2] = q[2];
        }
        if (o[2] != 1 && o[2] != 0) { o[0] /= o[2]; o[1] /= o[2]; }
        sum[0] += o[0]; sum[1] += o[1]; ++got;
    }
    if (got) { out[0] = (float)(sum[0] / got); out[1] = (float)(sum[1] / got); }
}
static void gxd_draw(Gxd* g, const uint8_t* p, uint32_t vat, uint32_t count, uint32_t vs, const uint32_t at[21], const uint32_t desc[21]) {
    static const uint32_t comp[8] = {1, 1, 2, 2, 4, 4, 4, 4};
    GxdDraw d;
    const uint8_t *v = p + 3, *v0 = v;
    uint32_t coord[8] = {0};
    const uint32_t a = g->cp[0x70 + vat], fmt = gxd_bits(a, 1, 3), nc = (a & 1) ? 3 : 2, frac = gxd_bits(a, 4, 5);
    uint32_t i, k, used = 0;
    double sum[3] = {0, 0, 0};
    memset(&d, 0, sizeof d);
    d.frame = g->frame; d.order = g->order; d.pass = g->pass; d.who = g->bp[0xFF];
    d.prim = p[0] >> 3 & 7; d.count = count; d.direct = desc[9] == 1;
    if (!d.direct) d.key = gxd_hash(p, 3 + (size_t)count * vs, 2166136261u);
    for (i = 0; i < 3; ++i) { d.box[i] = 1e30f; d.box[3 + i] = -1e30f; }
    for (k = 0; k < count; ++k, v += vs) {
        const uint8_t* q = v + at[9];
        const uint32_t m = (desc[0] ? v[0] & 0x3F : g->cp[0x30] & 0x3F) * 4;
        float x[3] = {0, 0, 0};
        if (!desc[9]) break;
        if (desc[9] != 1) {
            const uint32_t idx = desc[9] == 2 ? q[0] : (uint32_t)q[0] << 8 | q[1];
            q = g->mem((g->cp[0xA0] & 0x3FFFFFFF) + idx * (g->cp[0xB0] & 0xFF), nc * comp[fmt]);
            if (!q) continue;
        }
        for (i = 0; i < nc; ++i) {
            const float s = 1.0f / (float)(1u << frac);
            switch (fmt) {
            case 0: x[i] = q[i] * s; break;
            case 1: x[i] = (int8_t)q[i] * s; break;
            case 2: x[i] = (uint16_t)(q[2 * i] << 8 | q[2 * i + 1]) * s; break;
            case 3: x[i] = (int16_t)(q[2 * i] << 8 | q[2 * i + 1]) * s; break;
            default: x[i] = gxd_f(gxd_b32(q + 4 * i)); break;
            }
        }
        for (i = 0; i < 3; ++i) {
            const uint32_t* r = &g->xf[(m + 4 * i) & 0xFF];
            const float w = gxd_f(r[0]) * x[0] + gxd_f(r[1]) * x[1] + gxd_f(r[2]) * x[2] + gxd_f(r[3]);
            if (w < d.box[i]) d.box[i] = w;
            if (w > d.box[3 + i]) d.box[3 + i] = w;
            sum[i] += w;
        }
    }
    for (i = 0; i < 3; ++i) d.centre[i] = count ? (float)(sum[i] / count) : 0;
    for (i = 0; i < 7; ++i) d.proj[i] = gxd_f(g->xf[0x1020 + i]);
    for (i = 0; i < 6; ++i) d.view[i] = gxd_f(g->xf[0x101A + i]);
    d.gen = g->bp[0];
    for (i = 0; i <= gxd_bits(g->bp[0], 10, 4); ++i) {   /* the stages in use */
        const uint32_t o = g->bp[0x28 + i / 2] >> (i & 1 ? 12 : 0) & 0xFFF, ks = g->bp[0xF6 + i / 2] >> (i & 1 ? 14 : 4) & 0x3FF;
        uint32_t w[4];
        w[0] = g->bp[0xC0 + 2 * i] & 0xFFFFFF; w[1] = g->bp[0xC1 + 2 * i] & 0xFFFFFF; w[2] = o; w[3] = ks;
        if (i < 8) memcpy(d.stage[i], w, sizeof w);
        if (o >> 6 & 1) { if (!(used >> (o & 7) & 1)) coord[o & 7] = o >> 3 & 7; used |= 1u << (o & 7); }
    }
    for (i = 0; i < 4; ++i) d.swap[i] = (g->bp[0xF6 + 2 * i] & 0xF) | (g->bp[0xF7 + 2 * i] & 0xF) << 4;
    for (i = 0; i < 8; ++i) {
        static const uint8_t bpp[16] = {4, 8, 8, 16, 16, 16, 32, 8, 4, 8, 16, 8, 8, 8, 4, 8};
        uint32_t r0, phys, w, h, f, bytes, c, id = 0;
        const uint8_t* t;
        if (!(used >> i & 1)) continue;
        r0 = g->bp[(i < 4 ? 0x88 : 0xA8) + (i & 3)]; phys = (g->bp[(i < 4 ? 0x94 : 0xB4) + (i & 3)] & 0xFFFFFF) << 5;
        w = gxd_bits(r0, 0, 10) + 1; h = gxd_bits(r0, 10, 10) + 1; f = gxd_bits(r0, 20, 4);
        /* whole blocks: 8x8 for 4 bits a pixel, 8x4 for 8, 4x4 for 16 and 32 (no byte past them: what follows a
           texture in memory is not the same on both sides) */
        { const uint32_t bw = bpp[f] <= 8 ? 8 : 4, bh = bpp[f] == 4 ? 8 : 4;
          bytes = ((w + bw - 1) / bw * bw) * ((h + bh - 1) / bh * bh) * bpp[f] / 8; }
        for (c = 0; c < g->ncopies; ++c) if (g->copies[c] == phys) id = 1;
        if (!id) { t = g->mem(phys, bytes); id = t ? gxd_hash(t, bytes, 2166136261u) : 3; }
        for (k = 0; k < 8; ++k) if ((d.stage[k][2] >> 6 & 1) && (d.stage[k][2] & 7) == i && !(d.stage[k][2] >> 16)) d.stage[k][2] = (d.stage[k][2] & ~7u) | d.tex_count | 0x10000;
        if (d.tex_count < 4) { d.tex[d.tex_count] = id; d.tex_size[d.tex_count] = w << 16 | h; d.tex_addr[d.tex_count] = phys;
            d.tex_mode[d.tex_count] = g->bp[(i < 4 ? 0x80 : 0xA0) + (i & 3)] & 0xFF; gxd_uv(g, v0, vat, count, vs, at, desc, coord[i], d.uv[d.tex_count]); }
        ++d.tex_count;
    }
    for (i = 0; i < 4; ++i) {   /* low word: alpha 12-22, red 0-10; high word: green 12-22, blue 0-10 */
        const uint32_t* r = g->reg[i]; const uint32_t* q = g->konst[i];
        d.color[i] = (r[0] & 0xFF) << 24 | (r[1] >> 12 & 0xFF) << 16 | (r[1] & 0xFF) << 8 | (r[0] >> 12 & 0xFF);
        d.konst[i] = (q[0] & 0xFF) << 24 | (q[1] >> 12 & 0xFF) << 16 | (q[1] & 0xFF) << 8 | (q[0] >> 12 & 0xFF);
    }
    d.blend = g->bp[0x41]; d.zmode = g->bp[0x40]; d.alpha = g->bp[0xF3]; d.fog = g->bp[0xF1] >> 21 & 7;
    for (i = 0; i < 2; ++i) { d.amb[i] = g->xf[0x100A + i]; d.mat[i] = g->xf[0x100C + i]; }
    for (i = 0; i < 4; ++i) {
        const uint32_t c = d.chan[i] = g->xf[0x100E + i];
        if ((c >> 1 & 1) && (i & 1) < (g->xf[0x1009] & 3)) d.light_mask |= gxd_bits(c, 2, 4) | gxd_bits(c, 11, 4) << 4;
    }
    for (i = 0; i < 8; ++i) {
        if (!(d.light_mask >> i & 1)) continue;
        d.light_color[i] = g->xf[0x603 + 16 * i];
        for (k = 0; k < 3; ++k) d.light_pos[i][k] = gxd_f(g->xf[0x60A + 16 * i + k]);
        for (k = 0; k < 6; ++k) d.light_att[i][k] = gxd_f(g->xf[0x604 + 16 * i + k]);
    }
    if (desc[11] == 1 && count) for (i = 0; i < 4 && at[11] + i < vs; ++i) d.vcolor = d.vcolor << 8 | p[3 + at[11] + i];
    fwrite(&d, sizeof d, 1, g->out);
}

/* Reads whole commands; returns how many bytes it took (a cut-off command waits for the rest). */
static size_t gxd_run(Gxd* g, const uint8_t* p, size_t n, int depth) {
    size_t at = 0;
    while (at < n) {
        const uint8_t op = p[at];
        const uint8_t* q = p + at;
        const size_t left = n - at;
        if (op == 0x00 || op == 0x44 || op == 0x48) { ++at; continue; }
        if (op == 0x08) { if (left < 6) break; g->cp[q[1]] = gxd_b32(q + 2); at += 6; continue; }
        if (op == 0x10) {
            uint32_t h, len, a, i;
            if (left < 5) break;
            h = gxd_b32(q + 1); len = (h >> 16 & 0xF) + 1; a = h & 0xFFFF;
            if (left < 5 + 4 * (size_t)len) break;
            for (i = 0; i < len; ++i) if (a + i < 0x1100) g->xf[a + i] = gxd_b32(q + 5 + 4 * i);
            at += 5 + 4 * len; continue;
        }
        if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
            uint32_t w, arr, len, i; const uint8_t* m;
            if (left < 5) break;
            w = gxd_b32(q + 1); arr = 12 + ((op - 0x20) >> 3); len = (w >> 12 & 0xF) + 1;
            m = g->mem((g->cp[0xA0 + arr] & 0x3FFFFFFF) + (w >> 16) * (g->cp[0xB0 + arr] & 0xFF), 4 * len);
            if (m) for (i = 0; i < len; ++i) if ((w & 0xFFF) + i < 0x1100) g->xf[(w & 0xFFF) + i] = gxd_b32(m + 4 * i);
            at += 5; continue;
        }
        if (op == 0x40) {
            uint32_t size; const uint8_t* m;
            if (left < 9) break;
            size = gxd_b32(q + 5); m = g->mem(gxd_b32(q + 1) & 0x3FFFFFFF, size);
            if (m && depth < 2) gxd_run(g, m, size, depth + 1);
            at += 9; continue;
        }
        if (op == 0x61) {
            uint32_t r, w;
            if (left < 5) break;
            r = q[1]; w = gxd_b32(q + 1) & 0xFFFFFF;
            if (r == 0xFE) { g->bpmask = w; at += 5; continue; }
            w = (g->bp[r] & ~g->bpmask) | (w & g->bpmask); g->bpmask = 0xFFFFFF;
            g->bp[r] = w;
            if (r >= 0xE0 && r <= 0xE7) (w >> 23 & 1 ? g->konst : g->reg)[(r - 0xE0) >> 1][r & 1] = w;
            if (r == 0x52) {
                if (!(w >> 14 & 1)) { const uint32_t to = (g->bp[0x4B] & 0xFFFFFF) << 5; uint32_t c; ++g->pass;
                    for (c = 0; c < g->ncopies && g->copies[c] != to; ++c) {}
                    if (c == g->ncopies && c < 64) g->copies[g->ncopies++] = to; }
            }
            at += 5; continue;
        }
        if (op >= 0x80 && op < 0xC0) {
            uint32_t a[21], d[21], count, vs;
            if (left < 3) break;
            count = (uint32_t)q[1] << 8 | q[2]; vs = gxd_vertex(g->cp, op & 7, a, d);
            if (left < 3 + (size_t)count * vs) break;
            if (g->on && g->out) gxd_draw(g, q, op & 7, count, vs, a, d);
            ++g->order; at += 3 + (size_t)count * vs; continue;
        }
        ++g->unknown; ++at;
    }
    return at;
}

static void gxd_feed(Gxd* g, const uint8_t* p, size_t n) {
    size_t took;
    if (!g->have) {
        took = gxd_run(g, p, n, 0);
        p += took; n -= took;
        if (!n) return;
    }
    if (g->have + n > g->cap) { g->cap = (g->have + n) * 2 + 65536; g->carry = (uint8_t*)realloc(g->carry, g->cap); }
    memcpy(g->carry + g->have, p, n); g->have += n;
    if (g->have > n) {
        took = gxd_run(g, g->carry, g->have, 0);
        memmove(g->carry, g->carry + took, g->have - took); g->have -= took;
    }
}

static void gxd_init(Gxd* g, GxdMem mem, const char* path) {
    memset(g, 0, sizeof *g);
    g->mem = mem; g->bpmask = 0xFFFFFF; g->out = fopen(path, "wb");
}
/* GXD_FRAMES=from:to:step (game frames; -123 is the first): which frames are written. */
static int gxd_wanted(int32_t f) {
    static int read, from, to, step;
    if (!read) { const char* e = getenv("GXD_FRAMES"); read = 1; from = -39; to = 1 << 30; step = 60; if (e) sscanf(e, "%d:%d:%d", &from, &to, &step); if (step < 1) step = 1; }
    return f >= from && f <= to && (f - from) % step == 0;
}
static void gxd_begin(Gxd* g, int32_t f) { g->frame = f; g->order = g->pass = 0; g->on = gxd_wanted(f); }
#endif
