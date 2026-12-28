/* A PhobGCC's stick filters, a step a millisecond: smart snapback, waveshaping and smoothing, as its firmware does them (0.31:
 * runKalman, runWaveShaping and the smoothing in readSticks, with recomputeGains' numbers at 1000 Hz). Options > Controllers >
 * Phob draws with it what a setting does to a stick let go or pushed fast (mu_controllers_phobset.c): a picture of the filter,
 * not the game's input. Nothing a controller sends goes through it.
 *
 * From PhobGCC-SW (https://github.com/PhobGCC/PhobGCC-SW, GPL-3.0), by Phobos132, FrostSSBM, CarVac, NiceMitch and the PhobGCC
 * contributors, through Melee Unlocked's port of it. SPDX-License-Identifier: GPL-3.0-only */
#include <math.h>
#include <string.h>
#include "mu_controllers.h"

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }
static f32 smoothing(int v) { return powf(1.0f - (v <= 8 ? v / 10.0f : v / 100.0f + 0.72f), 1.2f); }
static f32 damp(int v) { return v >= 0 ? 0.125f * powf(2.0f, (v - 4) / 3.0f) * 1.2f : 1.0f - 0.25f * powf(2.0f, (v + 4) / 3.0f); }
static f32 shape(int v)
{
    v = v < 0 ? -v : v;
    return v == 0 ? 0.0f : v <= 5 ? 1.0f / (440 - 40 * v) : v <= 15 ? 1.0f / (340 - 20 * v) : 1.0f / (100 - 4 * v);
}

void mc_phob_rest(McFilter* st) { memset(st, 0, sizeof *st); }

void mc_phob_filter(McFilter* st, const f32* z, const McFilterSet* s, int cstick, f32* out)   /* the C-stick has no smart snapback */
{
    const f32 F = 1.0f / 1.2f, VT = (1 / F) * (1 / F), AT = (1 / (3 * F)) * (1 / (3 * F));
    const f32 d2 = least(1e4f, z[0] * z[0] + z[1] * z[1]) / 1e4f, d6 = d2 * d2 * d2, wx = shape(s->wave[0]);
    int k;
    for (k = 0; k < 2; k++) {
        f32 pos = z[k];
        if (!cstick) {
            const f32 op = st->p[k], of = st->f[k], ov = st->v[k], v = z[k] - op, vs = 0.5f * (v + ov), acc = v - ov;
            const f32 D = damp(s->snap[k]), w1 = most(1.0f - least(1.0f, vs * vs * VT + acc * acc * AT), d6);
            f32 f = z[k];
            if (s->snap[k] > 0) {
                st->vf[k] = d2 * v + (1 - 0.1f * F) * (1 - d2) * st->vf[k] + 0.01f * F * (op - of);
                f = w1 * z[k] + (1 - w1) * (of + (1 - D) * st->vf[k]);
            } else if (s->snap[k] < 0) {
                f = w1 * z[k] + (1 - w1) * (of * D + z[k] * (1 - D));
            }
            st->p[k] = z[k];
            st->v[k] = v;
            st->f[k] = pos = f;
        }
        {
            const f32 q = shape(s->wave[k]), hi = s->wave[k] < 0 ? 3.0f : 0.0f, v = pos - st->w[k], vs = 0.5f * (v + st->wv[k]), acc = v - st->wv[k];
            const f32 o = least(1.0f, vs * vs * VT * q + hi * acc * acc * AT * (cstick || !k ? q : wx)), r = st->wo[k] * o + pos * (1 - o);
            const f32 g = smoothing(s->smooth[k]);
            st->w[k] = pos;
            st->wv[k] = v;
            st->wo[k] = r;
            out[k] = st->s[k] = g * r + (1 - g) * st->s[k];
        }
    }
}
