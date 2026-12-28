// Melee's particle system for the launcher (particles.h). Names in the comments are the decomp's
// (sysdolphin/baselib particle.c, generator.c, psappsrt.c, psdisp.c, psdisptev.c); the code follows
// it step for step, including its oddities, since they decide what the game draws.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "particles.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace launcher {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kFltMin = 1.1754944e-38f;

// Particle kinds (HSD_ParticleKind) and generator types.
constexpr uint32_t kGrav = 1u << 0, kFric = 1u << 1, kTornado = 1u << 2, kTexEdge = 1u << 3, kComTlut = 1u << 4,
                   kMirrorS = 1u << 5, kMirrorT = 1u << 6, kPrimEnv = 1u << 7, kTexInterpNear = 1u << 9,
                   kDispTexture = 1u << 10, kTexFlipS = 1u << 18, kTexFlipT = 1u << 19, kTrail = 1u << 20,
                   kDirVec = 1u << 21, kDispFog = 1u << 24, kDispPoint = 1u << 30, kDispLighting = 1u << 31;
constexpr int kStatusOnce = 1, kStatusStill = 2;

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
float bef(const uint8_t* p) { const uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return f; }

void normalize(float v[3]) {
  const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; }
}
void cross(const float a[3], const float b[3], float o[3]) {
  const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
  o[0] = x; o[1] = y; o[2] = z;
}
// HSD_MtxGetScale: the lengths of the matrix's columns (the first negated in a mirrored matrix).
void matrix_scale(const Mtx34& m, float out[3]) {
  float c[3][3];
  for (int k = 0; k < 3; ++k) for (int r = 0; r < 3; ++r) c[k][r] = m.m[r][k];
  for (int k = 0; k < 3; ++k) out[k] = std::sqrt(c[k][0] * c[k][0] + c[k][1] * c[k][1] + c[k][2] * c[k][2]);
  float x[3];
  cross(c[0], c[1], x);
  if (x[0] * c[2][0] + x[1] * c[2][1] + x[2] * c[2][2] < 0) out[0] = -out[0];
}
// PSMTXMultVec without the translation applied... with it (PSMTXMultVec applies the translation).
void mult(const Mtx34& m, const float in[3], float out[3]) {
  const float x = in[0], y = in[1], z = in[2];
  for (int r = 0; r < 3; ++r) out[r] = m.m[r][0] * x + m.m[r][1] * y + m.m[r][2] * z + m.m[r][3];
}
// PSMTXRotAxisRad.
Mtx34 rot_axis(const float axis_in[3], float rad) {
  float a[3] = {axis_in[0], axis_in[1], axis_in[2]};
  normalize(a);
  const float s = std::sin(rad), c = std::cos(rad), t = 1.0f - c;
  Mtx34 m;
  m.m[0][0] = t * a[0] * a[0] + c;        m.m[0][1] = t * a[0] * a[1] - s * a[2]; m.m[0][2] = t * a[0] * a[2] + s * a[1];
  m.m[1][0] = t * a[0] * a[1] + s * a[2]; m.m[1][1] = t * a[1] * a[1] + c;        m.m[1][2] = t * a[1] * a[2] - s * a[0];
  m.m[2][0] = t * a[0] * a[2] - s * a[1]; m.m[2][1] = t * a[1] * a[2] + s * a[0]; m.m[2][2] = t * a[2] * a[2] + c;
  m.m[0][3] = m.m[1][3] = m.m[2][3] = 0;
  return m;
}
float atan2_guarded(float y, float x, float when_zero_sign) {
  // The decomp's pattern: |x| below FLT_MIN gives +-pi/2 by the sign of `when_zero_sign`.
  if (std::fabs(x) < kFltMin) return when_zero_sign >= 0.0f ? 1.5707964f : -1.5707964f;
  return std::atan2(y, x);
}
uint8_t lerp_color(uint8_t target, uint8_t from, int step) {   // ((target << 16) + step * (from - target)) >> 16
  return (uint8_t)((((int32_t)target << 16) + step * ((int32_t)from - (int32_t)target)) >> 16);
}
}  // namespace

// ================================================================ the bank
bool ParticleBank::load(const Archive& a, uint32_t table, uint32_t base) {
  uint32_t cmd = 0, tex = 0;
  if (!a.pointer(table, &cmd) || !a.pointer(table + 4, &tex)) return false;
  return load_banks(a, cmd, tex, base);
}

bool ParticleBank::load_banks(const Archive& a, uint32_t cmd, uint32_t tex, uint32_t base) {
  lists_.clear();
  groups_.clear();
  base_ = base;
  const uint8_t* all = a.bytes(0, a.size());
  if (!all) return false;
  data_.assign(all, all + a.size());
  data_.resize(data_.size() + 64, 0xFF);   // a script that runs off the end meets END
  auto u32 = [&](uint32_t at) -> uint32_t { return at + 4 <= a.size() ? be32(&data_[at]) : 0; };
  auto u16 = [&](uint32_t at) -> uint16_t { return at + 2 <= a.size() ? be16(&data_[at]) : 0; };
  auto f32 = [&](uint32_t at) { const uint32_t u = u32(at); float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; };
  // psInitDataBankLocate / Load: the command bank's version, its lists (offsets from the bank).
  const uint16_t version = u16(cmd);
  uint32_t first = 0, total = 0, offsets = 0;
  if (version == 0) { total = u32(cmd + 4); offsets = cmd + 8; first = 0; }
  else if (version >= 0x40 && version <= 0x43) { first = u32(cmd + 4); total = u32(cmd + 8) + first; offsets = cmd + 12 - 4 * first; }
  else return false;
  if (total < first || total - first > 4096) return false;
  first_ = (int)first;
  lists_.resize(total - first);
  for (uint32_t i = first; i < total; ++i) {
    const uint32_t rel = u32(offsets + 4 * i);
    if (!rel) continue;
    const uint32_t at = cmd + rel;
    if (at + 0x3C > a.size()) continue;
    CmdList& l = lists_[i - first];
    l.type = u16(at);
    l.tex_group = u16(at + 2);
    l.gen_life = u16(at + 4);
    l.life = u16(at + 6);
    l.kind = (u32(at + 8) & 0xF1FFFFFFu) | 0x08000000u;   // Locate's phase 2: the sort bucket
    l.grav = f32(at + 0x0C);
    l.fric = f32(at + 0x10);
    for (uint32_t k = 0; k < 3; ++k) l.vel[k] = f32(at + 0x14 + 4 * k);
    l.radius = f32(at + 0x20);
    l.angle = f32(at + 0x24);
    l.random = f32(at + 0x28);
    l.size = f32(at + 0x2C);
    for (uint32_t k = 0; k < 3; ++k) l.param[k] = f32(at + 0x30 + 4 * k);
    l.cmds = &data_[at + 0x3C];
  }
  // The texture bank: groups (offsets from the bank), each its images and palettes.
  const uint32_t groups = u32(tex);
  if (groups > 1024) return false;
  groups_.resize(groups);
  for (uint32_t g = 0; g < groups; ++g) {
    const uint32_t rel = u32(tex + 4 + 4 * g);
    if (!rel) continue;
    const uint32_t at = tex + rel;
    TexGroup& t = groups_[g];
    const uint32_t num = u32(at);
    if (num == 0 || num > 256) continue;
    t.fmt = u32(at + 4);
    t.tlut_fmt = u32(at + 8);
    t.width = u32(at + 0x0C);
    t.height = u32(at + 0x10);
    t.palnum = u16(at + 0x14);
    t.palflag = u16(at + 0x16);
    for (uint32_t k = 0; k < num; ++k) { const uint32_t o = u32(at + 0x18 + 4 * k); t.images.push_back(o ? tex + o : 0); }
    if (t.fmt == 8 || t.fmt == 9 || t.fmt == 10) {
      // One palette (palflag 1), palnum of them, or one per image.
      const uint32_t n = (t.palflag & 1) ? 1 : t.palnum ? t.palnum : num;
      for (uint32_t k = 0; k < n; ++k) { const uint32_t o = u32(at + 0x18 + 4 * (num + k)); t.palettes.push_back(o ? tex + o : 0); }
    }
  }
  return true;
}

// ================================================================ objects
void ParticleSystem::reset(uint32_t seed) {
  particles_.clear(); generators_.clear(); appsrts_.clear();
  free_particles_.clear(); free_generators_.clear(); free_appsrts_.clear();
  for (auto& h : heads_) h = nullptr;
  for (auto& h : xlu_) h = nullptr;
  gens_ = cursor_ = nullptr;
  once_.clear();
  next_id_ = 0x100;
  frame_ = 123;
  for (bool& b : point_set_) b = false;
  seed_ = seed;
}

ParticleSystem::Particle* ParticleSystem::new_particle() {
  Particle* p;
  if (!free_particles_.empty()) { p = free_particles_.back(); free_particles_.pop_back(); }
  else { particles_.emplace_back(); p = &particles_.back(); }
  *p = Particle{};
  p->live = true;
  return p;
}
ParticleSystem::Generator* ParticleSystem::new_generator() {
  Generator* g;
  if (!free_generators_.empty()) { g = free_generators_.back(); free_generators_.pop_back(); }
  else { generators_.emplace_back(); g = &generators_.back(); }
  *g = Generator{};
  g->live = true;
  return g;
}
// psAddGeneratorAppSRT.
ParticleSystem::AppSrt* ParticleSystem::new_appsrt(int status, uint16_t idnum) {
  AppSrt* s;
  if (!free_appsrts_.empty()) { s = free_appsrts_.back(); free_appsrts_.pop_back(); }
  else { appsrts_.emplace_back(); s = &appsrts_.back(); }
  *s = AppSrt{};
  s->live = true;
  s->used = 1;
  s->status = (uint8_t)status;
  s->idnum = idnum;
  return s;
}
ParticleSystem::AppSrt* ParticleSystem::add_appsrt(Generator* g, int status) {
  if (!g) return nullptr;
  return g->appsrt = new_appsrt(status, g->idnum);
}
int ParticleSystem::attach(Particle* p, AppSrt* s) {   // psAttachParticleAppSRT
  if (!s || !p || p->appsrt) return -1;
  p->appsrt = s;
  return ++s->used;
}
int ParticleSystem::attach(Generator* g, AppSrt* s) {   // psAttachGeneratorAppSRT
  if (!s || !g || g->appsrt) return -1;
  g->appsrt = s;
  return ++s->used;
}
int ParticleSystem::detach(Particle* p) {   // psRemoveParticleAppSRT
  AppSrt* s = p->appsrt;
  if (!s) return -1;
  const int n = --s->used;
  if (n == 0) { s->live = false; free_appsrts_.push_back(s); }
  p->appsrt = nullptr;
  return n;
}
int ParticleSystem::detach(Generator* g) {   // psRemoveGeneratorSRT
  AppSrt* s = g->appsrt;
  if (!s) return -1;
  if (s->gp == g) s->gp = nullptr;
  const int n = --s->used;
  if (n == 0) { s->live = false; free_appsrts_.push_back(s); }
  g->appsrt = nullptr;
  return n;
}
uint16_t ParticleSystem::new_id() {   // psGetNewIDNum
  ++next_id_;
  if (next_id_ < 256) next_id_ = 256;
  return next_id_;
}
const ParticleBank::CmdList* ParticleSystem::cmd_list(int bank, int id) const {
  if (bank < 0 || bank >= kBanks || !banks_[bank]) return nullptr;
  return banks_[bank]->list(id);
}
const ParticleBank::TexGroup* ParticleSystem::tex_group(int bank, int group) const {
  if (bank < 0 || bank >= kBanks || !banks_[bank]) return nullptr;
  return banks_[bank]->tex_group(group);
}
size_t ParticleSystem::particle_count() const {
  size_t n = 0;
  for (const Particle* h : heads_) for (const Particle* p = h; p; p = p->next) ++n;
  return n;
}
size_t ParticleSystem::generator_count() const {
  size_t n = 0;
  for (const Generator* g = gens_; g; g = g->next) ++n;
  return n;
}

// ================================================================ particles (particle.c)
// psGenerateParticle0.
ParticleSystem::Particle* ParticleSystem::emit(Particle** head, int link, int bank, uint32_t kind, uint16_t tex_group, const uint8_t* cmds,
                                               int life, int palflag, const float pos[3], const float vel[3], float size, float grav,
                                               float fric, Generator* gp, bool run) {
  Particle* pp = new_particle();
  pp->idnum = gp ? gp->idnum : new_id();
  pp->appsrt = nullptr;
  if (gp && gp->appsrt) attach(pp, gp->appsrt);
  if (!head) head = &heads_[link & (kLinks - 1)];
  pp->next = *head;
  *head = pp;
  pp->bank = (uint8_t)bank;
  pp->link = (uint8_t)link;
  pp->kind = kind;
  pp->tex_group = (uint8_t)tex_group;
  for (int k = 0; k < 3; ++k) { pp->pos[k] = pos[k]; pp->vel[k] = vel[k]; }
  pp->size = size;
  pp->grav = grav;
  pp->fric = fric;
  pp->life = (uint16_t)(life + 1);
  pp->cmds = cmds;
  pp->mark = pp->pc = 0;
  if (palflag) pp->kind |= kComTlut;
  pp->wait = cmds ? 1 : 0;
  pp->gen = gp;
  if (gp) ++gp->num_child;
  // efLib_Cb_ParticleRender (the hook efLib_Cb_PtclAppSRTHook gives some generators): the particle
  // takes its own copy of the transform, fixed from then on.
  if (gp && gp->own_appsrt && pp->appsrt) {
    AppSrt* from = pp->appsrt;
    float t[3], r[3], s[3];
    std::memcpy(t, from->translate, sizeof t); std::memcpy(r, from->rot, sizeof r); std::memcpy(s, from->scale, sizeof s);
    detach(pp);
    if (AppSrt* own = (pp->appsrt = new_appsrt(1, pp->idnum))) {
      std::memcpy(own->translate, t, sizeof t); std::memcpy(own->rot, r, sizeof r); std::memcpy(own->scale, s, sizeof s);
    }
  }
  if (run) interpret(pp, nullptr);
  return pp;
}

// The inline psSpawnChild: a particle of a command list, at the origin, not interpreted.
ParticleSystem::Particle* ParticleSystem::spawn_child(Particle** head, int link, int bank, int id) {
  if (link >= 8 || bank >= kBanks) return nullptr;
  const ParticleBank::CmdList* cl = cmd_list(bank, id);
  if (!cl) return nullptr;
  const ParticleBank::TexGroup* tg = tex_group(bank, cl->tex_group);
  const float zero[3] = {0, 0, 0};
  return emit(head, link, bank, cl->kind, cl->tex_group, cl->cmds, cl->life, tg ? tg->palflag : 0, zero, cl->vel, cl->size, cl->grav,
              cl->fric, nullptr, false);
}

// hsd_80398F8C: the velocity spread in a cone of `angle` around its own direction.
void ParticleSystem::spread(Particle* pp, float angle) {
  const float vx = pp->vel[0], vy = pp->vel[1], vz = pp->vel[2];
  const float az = atan2_guarded(vy, vz, vy);
  const float sin_a = std::sin(az), cos_a = std::cos(az);
  const float t = vy * sin_a + vz * cos_a;
  const float el = atan2_guarded(vx, t, vx);
  const float sin_e = std::sin(el), cos_e = std::cos(el);
  float mag = vx * vx + vy * vy + vz * vz;
  if (mag > 0) mag = std::sqrt(mag);
  const float r = (float)(3.141592653589793 * randf() * 2.0);
  const float sa = mag * std::sin(angle);
  const float cr = sa * std::cos(r), sr = sa * std::sin(r);
  const float ca = mag * std::cos(angle);
  pp->vel[0] = cr * cos_e + ca * sin_e;
  pp->vel[1] = cos_e * (ca * sin_a) + (sin_e * (-cr * sin_a) + sr * cos_a);
  pp->vel[2] = cos_e * (ca * cos_a) + (sin_e * (-cr * cos_a) - sr * sin_a);
}

// Commands 0xA5, 0xEF and 0xF0: a generator from a particle, sharing its joint, its kind of
// attachment and its transform. flags < 0: keep the list's sort bucket.
void ParticleSystem::child_generator(Particle* pp, int idx, int flags) {
  Generator* g = generator(pp->link, pp->bank, idx);
  if (!g) return;
  g->idnum = pp->idnum;
  if (pp->gen) g->jobj = pp->gen->jobj;
  g->type |= 0x100;
  if (pp->gen) {
    g->type |= pp->gen->type & 0x1E00;
    if (g->kind & (1u << 17)) g->type &= ~(1u << 9);
  }
  if (pp->appsrt) attach(g, pp->appsrt);
  if (flags >= 0) g->kind = (g->kind & 0xF1FFFFFFu) | ((uint32_t)(flags & 7) << 25);
  if (pp->appsrt) {
    if (!g->appsrt) return;
    if (g->appsrt == pp->appsrt) { for (int k = 0; k < 3; ++k) g->pos[k] = pp->pos[k]; }
    else for (int k = 0; k < 3; ++k) g->appsrt->translate[k] = pp->appsrt->translate[k];
  } else if (g->appsrt) {
    for (int k = 0; k < 3; ++k) g->appsrt->translate[k] = pp->pos[k];
  } else {
    for (int k = 0; k < 3; ++k) g->pos[k] = pp->pos[k];
  }
}

void ParticleSystem::clear_point(Particle* p) {   // psClearPointJObj
  if (p->kind & 0x8000) point_set_[(p->kind >> 12) & 7] = false;
}

// hsd_8039930C: a particle's frame. Returns the next particle to update.
ParticleSystem::Particle* ParticleSystem::interpret(Particle* pp, Particle* prev) {
  if (pp->kind & 0x800) return pp->next;
  // ---- the timed changes
  if (pp->size_count) { pp->size += (pp->size_target - pp->size) / (float)pp->size_count; --pp->size_count; }
  if (pp->prim_count && --pp->prim_remain == 0) { pp->prim_count = 0; std::memcpy(pp->prim, pp->prim_target, 4); }
  if (pp->env_count && --pp->env_remain == 0) { pp->env_count = 0; std::memcpy(pp->env, pp->env_target, 4); }
  if (pp->mat_count && --pp->mat_remain == 0) { pp->mat_count = 0; pp->mat_rgb = pp->mat_rgb_target; pp->mat_a = pp->mat_a_target; }
  if (pp->amb_count && --pp->amb_remain == 0) { pp->amb_count = 0; pp->amb_rgb = pp->amb_rgb_target; pp->amb_a = pp->amb_a_target; }
  if (pp->acmp_count && --pp->acmp_remain == 0) { pp->acmp_count = 0; pp->acmp1 = pp->acmp1_target; pp->acmp2 = pp->acmp2_target; }
  if (pp->rot_count) { pp->rotate += (pp->rot_target - pp->rotate) / (float)pp->rot_count; --pp->rot_count; }

  // ---- the script
  if (pp->wait && --pp->wait == 0 && pp->cmds) {
    uint16_t operand = 0;
    const uint8_t* pc = pp->cmds + pp->pc;
    auto rf = [&]() { const float v = bef(pc); pc += 4; return v; };
    auto count = [&](uint16_t& c) { c = *pc++; if (c & 0x80) c = (uint16_t)(((c & 0x7F) << 8) + *pc++); };
    // The colour of a timed change as it stands now (its start for the next change).
    auto settle = [](uint8_t cur[4], const uint8_t target[4], uint16_t remain, uint16_t cnt) {
      if (!cnt) return;
      const int step = ((int32_t)remain << 16) / (int32_t)cnt;
      for (int k = 0; k < 4; ++k) cur[k] = lerp_color(target[k], cur[k], step);
    };
    auto add_random = [&](uint8_t& v, float delta) {
      float x = (float)v + delta;
      x = std::clamp(x, 0.0f, 255.0f);
      v = (uint8_t)(int32_t)x;
    };
    auto enable_texture = [&]() {
      const ParticleBank::TexGroup* tg = tex_group(pp->bank, pp->tex_group);
      if (tg && pp->pose < tg->images.size() && tg->images[pp->pose]) pp->kind |= kDispTexture;
    };
    // A child particle beside this one, run now (it comes after it in the list).
    auto child = [&](int idx, bool remap, bool with_vel) -> void {
      (void)remap;   // the remap table (hsd_804D0948) is never set for Melee's banks
      Particle* c = spawn_child(&pp->next, pp->link, pp->bank, idx);
      if (!c) return;
      c->idnum = pp->idnum;
      c->gen = pp->gen;
      if (pp->gen) ++pp->gen->num_child;
      if (pp->appsrt) attach(c, pp->appsrt);
      for (int k = 0; k < 3; ++k) c->pos[k] = pp->pos[k];
      if (with_vel) for (int k = 0; k < 3; ++k) c->vel[k] = pp->vel[k];
      interpret(c, pp);
    };
    int guard = 0;
    for (;;) {
      if (++guard > 4096) { pp->life = 1; break; }   // a script that never waits
      const uint8_t opcode = *pc++;
      if (opcode < 0x80) {
        operand = opcode & 0x1F;
        if (opcode & 0x20) operand = (uint16_t)((operand << 8) + *pc++);
        if ((opcode & 0xC0) == 0x40) {   // the texture's image
          pp->pose = *pc++;
          enable_texture();
        }
      } else {
        operand = 0;
        uint8_t cls = opcode & 0xF8;
        if (cls > 0x98) {
          cls = opcode & 0xF0;
          if (cls != 0xC0 && cls != 0xD0) cls = opcode;
        }
        bool stop = false;
        switch (cls) {
          case 0x80: for (int k = 0; k < 3; ++k) if (opcode & (1 << k)) pp->pos[k] = rf(); break;
          case 0x88: for (int k = 0; k < 3; ++k) if (opcode & (1 << k)) pp->pos[k] += rf(); break;
          case 0x90: for (int k = 0; k < 3; ++k) if (opcode & (1 << k)) pp->vel[k] = rf(); break;
          case 0x98: for (int k = 0; k < 3; ++k) if (opcode & (1 << k)) pp->vel[k] += rf(); break;
          case 0xA0: count(pp->size_count); pp->size_target = rf(); if (!pp->size_count) pp->size = pp->size_target; break;
          case 0xA1: pp->kind &= ~kDispTexture; break;
          case 0xA2: pp->grav = rf(); if (pp->grav == 0.0f) pp->kind &= ~kGrav; else pp->kind |= kGrav; break;
          case 0xA3: pp->fric = rf(); if (pp->fric == 1.0f) pp->kind &= ~kFric; else pp->kind |= kFric; break;
          case 0xA4: { const int idx = be16(pc); pc += 2; child(idx, false, false); break; }
          case 0xF1: { const int idx = be16(pc); pc += 2; child(idx, true, false); break; }
          case 0xA5: { const int idx = be16(pc); pc += 2; child_generator(pp, idx, -1); break; }
          case 0xEF:
          case 0xF0: { const int idx = be16(pc); const int fl = pc[2]; pc += 3; child_generator(pp, idx, fl); break; }
          case 0xA6: {
            const int base = be16(pc), range = be16(pc + 2);
            pc += 4;
            pp->life = (uint16_t)(base + (int32_t)((float)range * randf()));
            break;
          }
          case 0xA7: {
            const int threshold = *pc++;
            if (threshold >= (int32_t)(100.0f * randf())) { pp->life = 1; stop = true; }
            break;
          }
          case 0xA8: for (int k = 0; k < 3; ++k) { const float v = rf(); pp->pos[k] += 2.0f * v * randf() - v; } break;
          case 0xA9: spread(pp, rf()); break;
          case 0xAA: {
            int idx = be16(pc);
            const int range = be16(pc + 2);
            pc += 4;
            idx += (int32_t)((float)range * randf());
            Particle* c = spawn_child(&pp->next, pp->link, pp->bank, idx);
            if (c) {
              for (int k = 0; k < 3; ++k) c->pos[k] = pp->pos[k];
              c->idnum = pp->idnum;
              c->gen = pp->gen;
              if (pp->gen) ++pp->gen->num_child;
              if (pp->appsrt) attach(c, pp->appsrt);
              interpret(c, pp);
            }
            break;
          }
          case 0xAB: { const float s = rf(); for (float& v : pp->vel) v *= s; break; }
          case 0xAC: {
            count(pp->size_count);
            pp->size_target = rf();
            const float range = rf();
            pp->size_target += range * randf();
            if (!pp->size_count) pp->size = pp->size_target;
            break;
          }
          case 0xAD: pp->kind |= kPrimEnv; break;
          case 0xAE: pp->kind &= ~(kMirrorS | kMirrorT); break;
          case 0xAF: pp->kind = (pp->kind & ~kMirrorT) | kMirrorS; break;
          case 0xB0: pp->kind = (pp->kind & ~kMirrorS) | kMirrorT; break;
          case 0xB1: pp->kind |= kMirrorS | kMirrorT; break;
          case 0xB2: {   // into world space, its transform let go
            AppSrt* s = pp->appsrt;
            if (!s || s->xA2) break;
            if (s->gp) follow_joint(s->gp);
            s->mmtx = Mtx34::srt(s->scale, s->rot, s->translate);
            // Each coordinate uses the ones already changed (as the decomp does).
            const Mtx34& m = s->mmtx;
            pp->pos[0] = m.m[0][0] * pp->pos[0] + m.m[0][1] * pp->pos[1] + m.m[0][2] * pp->pos[2] + m.m[0][3];
            pp->pos[1] = m.m[1][0] * pp->pos[0] + m.m[1][1] * pp->pos[1] + m.m[1][2] * pp->pos[2] + m.m[1][3];
            pp->pos[2] = m.m[2][0] * pp->pos[0] + m.m[2][1] * pp->pos[1] + m.m[2][2] * pp->pos[2] + m.m[2][3];
            detach(pp);
            break;
          }
          case 0xB3: {
            if (pp->acmp_count) {
              const int step = ((int32_t)pp->acmp_remain << 16) / (int32_t)pp->acmp_count;
              pp->acmp1 = lerp_color(pp->acmp1_target, pp->acmp1, step);
              pp->acmp2 = lerp_color(pp->acmp2_target, pp->acmp2, step);
            }
            count(pp->acmp_count);
            pp->acmp_mode = *pc++;
            pp->acmp1_target = pc[0];
            pp->acmp2_target = pc[1];
            pc += 2;
            if (!pp->acmp_count) { pp->acmp1 = pp->acmp1_target; pp->acmp2 = pp->acmp2_target; pp->acmp_remain = 0; }
            else pp->acmp_remain = pp->acmp_count;
            break;
          }
          case 0xB4: pp->kind |= kTexInterpNear; break;
          case 0xB5: pp->kind &= ~kTexInterpNear; break;
          case 0xB6: {
            count(pp->rot_count);
            pp->rot_target += rf();
            if (!pp->rot_count) pp->rotate = pp->rot_target;
            break;
          }
          case 0xB7: {   // towards a marked point, at the same speed
            const int slot = (*pc++ + pp->jobj_ofs) & 7;
            if (!point_set_[slot]) break;
            float speed = pp->vel[0] * pp->vel[0] + pp->vel[1] * pp->vel[1] + pp->vel[2] * pp->vel[2];
            const float d[3] = {point_[slot][0] - pp->pos[0], point_[slot][1] - pp->pos[1], point_[slot][2] - pp->pos[2]};
            if (speed > 0) speed = std::sqrt(speed);
            float dist = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            if (dist == 0.0f) break;
            dist = std::sqrt(dist);
            const float s = speed / dist;
            for (int k = 0; k < 3; ++k) pp->vel[k] = d[k] * s;
            break;
          }
          case 0xB8: {   // pulled towards a marked point; gone when it gets there (applyForceJObj)
            const int slot = (*pc++ + pp->jobj_ofs) & 7;
            const float force = rf(), range = rf();
            if (!point_set_[slot] || range < 0.0f) break;
            const float d[3] = {point_[slot][0] - pp->pos[0], point_[slot][1] - pp->pos[1], point_[slot][2] - pp->pos[2]};
            const float dist = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            if (dist <= range * range) { pp->life = 1; stop = true; break; }
            if (dist == 0.0f) break;
            const float s = force / dist;
            for (int k = 0; k < 3; ++k) pp->vel[k] += s * d[k];
            break;
          }
          case 0xB9: { const int idx = be16(pc); pc += 2; child(idx, false, true); break; }
          case 0xF2: { const int idx = be16(pc); pc += 2; child(idx, true, true); break; }
          case 0xBA:
          case 0xBB: {   // a random change of the primary (BA) or environment (BB) colour's target
            uint8_t* cur = cls == 0xBA ? pp->prim : pp->env;
            uint8_t* target = cls == 0xBA ? pp->prim_target : pp->env_target;
            uint16_t& cnt = cls == 0xBA ? pp->prim_count : pp->env_count;
            uint16_t& remain = cls == 0xBA ? pp->prim_remain : pp->env_remain;
            settle(cur, target, remain, cnt);
            for (int k = 0; k < 4; ++k) {
              const float r = randf();
              const int8_t delta = (int8_t)*pc++;
              add_random(target[k], (float)(delta << 1) * r);
            }
            if (!cnt) std::memcpy(cur, target, 4);
            else remain = cnt;
            break;
          }
          case 0xBC: {
            pp->pose = *pc++;
            const float range = *pc++;
            pp->pose = (uint8_t)(int32_t)(range * randf() + (float)pp->pose);
            enable_texture();
            break;
          }
          case 0xBD: {   // the speed set (its direction kept)
            float speed = rf();
            const float range = rf();
            speed += range * randf();
            float mag = pp->vel[0] * pp->vel[0] + pp->vel[1] * pp->vel[1] + pp->vel[2] * pp->vel[2];
            if (mag > 0) mag = std::sqrt(mag);
            if (mag > 1e-10f) { speed /= mag; for (float& v : pp->vel) v *= speed; }
            break;
          }
          case 0xBE: for (int k = 0; k < 3; ++k) pp->vel[k] *= rf(); break;
          case 0xBF: { const uint8_t idx = *pc++; pp->kind |= ((uint32_t)((idx + pp->jobj_ofs) & 7) << 12) | 0x8000u; break; }
          case 0xC0:
          case 0xD0: {   // the primary (C0) or environment (D0) colour towards new values over a time
            uint8_t* cur = cls == 0xC0 ? pp->prim : pp->env;
            uint8_t* target = cls == 0xC0 ? pp->prim_target : pp->env_target;
            uint16_t& cnt = cls == 0xC0 ? pp->prim_count : pp->env_count;
            uint16_t& remain = cls == 0xC0 ? pp->prim_remain : pp->env_remain;
            settle(cur, target, remain, cnt);
            count(cnt);
            std::memcpy(target, cur, 4);
            for (int k = 0; k < 4; ++k) if (opcode & (1 << k)) target[k] = *pc++;
            if (!cnt) { std::memcpy(cur, target, 4); remain = 0; }
            else remain = cnt;
            break;
          }
          case 0xE0: {   // both colours' targets moved by the same random amounts
            settle(pp->prim, pp->prim_target, pp->prim_remain, pp->prim_count);
            settle(pp->env, pp->env_target, pp->env_remain, pp->env_count);
            for (int k = 0; k < 4; ++k) {
              const float r = randf();
              const int8_t delta = (int8_t)*pc++;
              const float d = (float)(delta << 1) * r;
              add_random(pp->prim_target[k], d);
              add_random(pp->env_target[k], d);
            }
            if (!pp->prim_count) std::memcpy(pp->prim, pp->prim_target, 4);
            pp->prim_remain = pp->prim_count;
            if (!pp->env_count) std::memcpy(pp->env, pp->env_target, 4);
            pp->env_remain = pp->env_count;
            break;
          }
          case 0xE9: {   // the same, by channel, in steps
            settle(pp->prim, pp->prim_target, pp->prim_remain, pp->prim_count);
            settle(pp->env, pp->env_target, pp->env_remain, pp->env_count);
            const int flags = *pc++, timing = *pc++;
            const float scale = timing ? (float)(int32_t)((float)(timing + 1) * randf()) / (float)timing : randf();
            for (int k = 0; k < 3; ++k) {
              if (!(flags & (1 << k))) continue;
              const int8_t delta = (int8_t)*pc++;
              const float d = scale * (float)(delta << 1);
              if (flags & 0x10) add_random(pp->prim_target[k], d);
              if (flags & 0x20) add_random(pp->env_target[k], d);
            }
            if (flags & 0x08) {
              float r = randf();
              const int8_t delta = (int8_t)*pc++;
              r = (float)(int32_t)((float)(timing + 1) * r);
              const float d = ((float)(delta << 1) * r) / (float)timing;
              if (flags & 0x10) add_random(pp->prim_target[3], d);
              if (flags & 0x20) add_random(pp->env_target[3], d);
            }
            if (!pp->prim_count) std::memcpy(pp->prim, pp->prim_target, 4);
            pp->prim_remain = pp->prim_count;
            if (!pp->env_count) std::memcpy(pp->env, pp->env_target, 4);
            pp->env_remain = pp->env_count;
            break;
          }
          case 0xE1: ++pc; break;   // a callback (Melee sets none)
          case 0xEC: pc += 5; break;   // user data (no generator of the preview has a hook for it)
          case 0xE2: pp->kind |= kTexEdge; break;
          case 0xE3: pp->pal = *pc++; break;
          case 0xE4:
          case 0xE5: {
            const uint32_t bit = cls == 0xE4 ? kTexFlipS : kTexFlipT;
            switch (*pc++ & 3) {
              case 0: pp->kind &= ~bit; break;
              case 1: pp->kind |= bit; break;
              case 2: pp->kind ^= bit; break;
              case 3: if (randf() < 0.5f) pp->kind &= ~bit; else pp->kind |= bit; break;
            }
            break;
          }
          case 0xE6: pp->kind |= kDirVec; break;
          case 0xE7: pp->kind &= ~kDirVec; break;
          case 0xE8: { const float t = rf(); if (t < 0.0f) pp->kind &= ~kTrail; else { pp->kind |= kTrail; pp->trail = t; } break; }
          case 0xEA:
          case 0xEB: {   // the lit particles' material (EA) or ambient (EB) grey and alpha
            const bool mat = cls == 0xEA;
            uint8_t& rgb = mat ? pp->mat_rgb : pp->amb_rgb;
            uint8_t& al = mat ? pp->mat_a : pp->amb_a;
            uint8_t& rgb_t = mat ? pp->mat_rgb_target : pp->amb_rgb_target;
            uint8_t& a_t = mat ? pp->mat_a_target : pp->amb_a_target;
            uint16_t& cnt = mat ? pp->mat_count : pp->amb_count;
            uint16_t& remain = mat ? pp->mat_remain : pp->amb_remain;
            if (cnt) {
              const int step = ((int32_t)remain << 16) / (int32_t)cnt;
              rgb = lerp_color(rgb_t, rgb, step);
              al = lerp_color(a_t, al, step);
            }
            count(cnt);
            const uint8_t flags = *pc++;
            rgb_t = rgb;
            if (flags & 1) rgb_t = *pc++;
            if (flags & 8) a_t = *pc++;
            if (!cnt) { rgb = rgb_t; remain = 0; }
            else remain = cnt;
            break;
          }
          case 0xED: {
            float base = rf();
            const float range = rf();
            const int timing = *pc++;
            if (timing) base = base + range * (float)(int32_t)((float)(timing + 1) * randf()) / (float)timing;
            else base = base + range * randf();
            pp->rot_target += base;
            pp->rotate += base;
            break;
          }
          case 0xFA: pp->loop_count = *pc++; pp->loop_pc = (uint16_t)(pc - pp->cmds); break;
          case 0xFB: if (--pp->loop_count != 0) pc = pp->cmds + pp->loop_pc; break;
          case 0xFC: pp->mark = (uint16_t)(pc - pp->cmds); break;
          case 0xFD: pc = pp->cmds + pp->mark; break;
          case 0xFE:
          case 0xFF: pp->life = 1; stop = true; break;
          default: break;
        }
        if (stop) break;
      }
      if (operand != 0) break;
    }
    pp->pc = (uint16_t)(pc - pp->cmds);
    pp->wait = operand;
  }

  // ---- its life
  if (--pp->life == 0) {
    if (!prev) heads_[pp->link] = pp->next;
    else prev->next = pp->next;
    Particle* next = pp->next;
    if (pp->gen) --pp->gen->num_child;
    if (pp->appsrt) {
      if (detach(pp) == 0 && !prev) {
        Particle* head = heads_[pp->link];
        if (head != next) next = head;
      }
    }
    clear_point(pp);
    pp->live = false;
    free_particles_.push_back(pp);
    return next;
  }

  // ---- its movement
  if (pp->kind & kTornado) {
    Generator* gp = pp->gen;
    const float sin_a = std::sin(pp->grav), sin_b = std::sin(pp->fric), cos_a = std::cos(pp->grav), cos_b = std::cos(pp->fric);
    pp->vel[2] += gp->aux[0];
    float r = std::fabs(gp->radius);
    r += pp->vel[2] * std::tan(std::fabs(gp->angle));
    r *= pp->vel[1];
    pp->vel[0] += gp->grav;
    const float d = r * std::cos(pp->vel[0]), e = r * std::sin(pp->vel[0]), nd = -d, vz = pp->vel[2];
    pp->pos[0] = gp->pos[0] + (d * cos_b + vz * sin_b);
    pp->pos[1] = gp->pos[1] + (cos_b * (vz * sin_a) + (sin_b * (nd * sin_a) + e * cos_a));
    pp->pos[2] = gp->pos[2] + (cos_b * (vz * cos_a) + (sin_b * (nd * cos_a) - e * sin_a));
  } else {
    if (pp->kind & kGrav) pp->vel[1] -= pp->grav;
    if (pp->kind & kFric) for (float& v : pp->vel) v *= pp->fric;
    for (int k = 0; k < 3; ++k) pp->pos[k] += pp->vel[k];
  }
  // A marked point follows it.
  if (pp->kind & 0x8000) {
    const int slot = (int)((pp->kind & 0x7000) >> 12);
    point_set_[slot] = true;
    std::memcpy(point_[slot], pp->pos, sizeof point_[slot]);
  }
  return pp->next;
}

// hsd_8039CEAC.
void ParticleSystem::update_particles(uint32_t mask) {
  uint32_t bits = mask;
  for (int i = 0; i < kLinks; ++i, bits >>= 1) {
    if (bits & 0x10000) continue;
    Particle* cur = heads_[i];
    Particle* prev = nullptr;
    while (cur) {
      Particle* next = interpret(cur, prev);
      if (!prev) { if (heads_[i] != next) prev = cur; }
      else if (next != prev->next) prev = cur;
      cur = next;
    }
  }
}

// ================================================================ generators (generator.c)
// hsd_8039D214 (and hsd_803983A4): where the joint is now, for the generator and its transform.
void ParticleSystem::follow_joint(Generator* g) {
  if (!(g->type & 0x100) || !g->jobj) return;
  const Mtx34& m = g->jobj->mtx;
  if (g->type & 0x200) for (int k = 0; k < 3; ++k) g->pos[k] = m.m[k][3];
  if ((g->type & 0x800) && g->appsrt && g->appsrt->gp == g) for (int k = 0; k < 3; ++k) g->appsrt->translate[k] = m.m[k][3];
  if ((g->type & 0x1000) && g->appsrt && g->appsrt->gp == g) matrix_scale(m, g->appsrt->scale);
}

// hsd_8039D71C: the joint's orientation applied to the generator's velocity (and a line's end).
void ParticleSystem::turn_by_joint(Generator* g) {
  if (!(g->type & 0x100) || !g->jobj) return;
  follow_joint(g);
  const Mtx34& m = g->jobj->mtx;
  float c[3][3];
  for (int k = 0; k < 3; ++k) { for (int r = 0; r < 3; ++r) c[k][r] = m.m[r][k]; normalize(c[k]); }
  const float v[3] = {g->vel[0], g->vel[1], g->vel[2]};
  for (int r = 0; r < 3; ++r) g->vel[r] = c[0][r] * v[0] + c[1][r] * v[1] + c[2][r] * v[2];
  if ((g->type & 0xF) == 1) {
    const float a[3] = {g->aux[0], g->aux[1], g->aux[2]};
    for (int r = 0; r < 3; ++r) g->aux[r] = m.m[r][0] * a[0] + m.m[r][1] * a[1] + m.m[r][2] * a[2];
  }
}

// hsd_8039D0A0: every particle of a generator gone at once.
void ParticleSystem::kill_particles_of(Generator* g) {
  Particle** head = &heads_[g->link & (kLinks - 1)];
  Particle* prev = nullptr;
  for (Particle* p = *head; p;) {
    Particle* next = p->next;
    if (p->idnum == g->idnum && p->gen == g) {
      if (!prev) *head = p->next; else prev->next = p->next;
      --g->num_child;
      if (p->appsrt) detach(p);
      clear_point(p);
      p->live = false;
      free_particles_.push_back(p);
    } else {
      prev = p;
    }
    p = next;
  }
}

// hsd_8039D3AC: a generator whose time is up goes, unless it still has particles (or shares its
// transform with something that does). Returns what the update loop continues from.
ParticleSystem::Generator* ParticleSystem::remove(Generator* g, Generator* prev) {
  if (g->type & 0x80) kill_particles_of(g);
  if (g->num_child) { g->random = 0; g->gen_life = 1; return g; }
  if ((g->type & 0x100) && g->jobj && (g->type & 0x1800)) {
    AppSrt* s = g->appsrt;
    if (s && s->gp == g && s->used != 1) { g->random = 0; g->gen_life = 1; return g; }
  }
  if (!prev) gens_ = g->next; else prev->next = g->next;
  if (g->appsrt) detach(g);
  g->jobj.reset();
  g->live = false;
  free_generators_.push_back(g);
  return prev;
}

void ParticleSystem::kill(Generator* gen) {   // hsd_8039D4DC
  cursor_ = nullptr;
  for (Generator* cur = gens_; cur; cur = cur->next) {
    if (cur == gen) {
      cursor_ = remove(gen, cursor_);
      if (cursor_) { while (cursor_->next) cursor_ = cursor_->next; }
      else if (gens_) { cursor_ = gens_; while (cursor_->next) cursor_ = cursor_->next; }
      return;
    }
    cursor_ = cur;
  }
}

void ParticleSystem::kill_attached(const PsJoint* joint) {   // hsd_8039D688
  Generator* g = gens_;
  cursor_ = nullptr;
  while (g) {
    Generator* next = g->next;
    if (joint && g->jobj.get() == joint) {
      if (g->appsrt && (g->type & 0x100)) g->type |= 0x80;
      cursor_ = remove(g, cursor_);
    } else {
      cursor_ = g;
    }
    g = next;
  }
}

// hsd_8039F05C.
#ifdef EFFECT_STARTS   // tests/state_compare/draws/effect_starts.py: what is started, beside the game's own list (the probe only)
extern void effect_started(int link, int bank, int id);
#else
static inline void effect_started(int, int, int) {}
#endif

ParticleSystem::Generator* ParticleSystem::generator(int link, int bank, int id) {
  effect_started(link, bank, id);
  if (bank >= kBanks || link >= 8) return nullptr;
  const ParticleBank::CmdList* cl = cmd_list(bank, id);
  if (!cl) return nullptr;
  // hsd_8039D9C8: in after the generator being updated (or after the first).
  Generator* g = new_generator();
  if (!cursor_ || !cursor_->next) {
    if (!gens_) { g->next = nullptr; gens_ = g; }
    else { g->next = gens_->next; gens_->next = g; }
  } else {
    g->next = cursor_->next->next;
    cursor_->next->next = g;
  }
  g->idnum = new_id();
  g->type = cl->type;
  g->bank = (uint8_t)bank;
  g->link = (uint8_t)link;
  g->kind = cl->kind;
  g->tex_group = (uint8_t)cl->tex_group;
  g->life = cl->life;
  g->gen_life = cl->gen_life;
  for (int k = 0; k < 3; ++k) { g->pos[k] = 0; g->vel[k] = cl->vel[k]; }
  g->grav = cl->grav;
  g->fric = cl->fric;
  g->size = cl->size;
  g->cmds = cl->cmds;
  g->radius = cl->radius;
  g->angle = cl->angle;
  g->random = cl->random;
  if (g->kind & 0x100) g->count = g->random < 0 ? ((1.0f + g->random > 1.1920929e-7f) ? 1.0f : 0.0f) : 0.9999999f;
  else if (g->random < 0) g->count = 0;
  else g->count = randf();
  if (const ParticleBank::TexGroup* tg = tex_group(bank, g->tex_group)) if (tg->palflag) g->kind |= 0x10;
  g->num_child = 0;
  switch (g->type & 0xF) {
    case 0: case 3: case 4: case 6: case 7:
      if (cl->param[0] == 0.0f && cl->param[1] == 0.0f) { g->aux[0] = 0; g->aux[1] = 6.2831855f; }
      else { g->aux[0] = cl->param[0]; g->aux[1] = cl->param[1]; }
      if ((g->type & 0xF) >= 6) g->aux[2] = cl->param[2];
      break;
    case 1: for (int k = 0; k < 3; ++k) g->aux[k] = cl->param[k]; break;
    case 5:
      for (int k = 0; k < 3; ++k) g->aux[k] = cl->param[k];
      for (int k = 3; k < 12; ++k) g->aux[k] = 0;
      g->aux[3] = cl->param[0]; g->aux[7] = cl->param[1]; g->aux[11] = cl->param[2];   // xx, yy, zz
      g->aux_flag = (uint16_t)((cl->param[0] < 0 ? 1 : 0) | (cl->param[1] < 0 ? 2 : 0) | (cl->param[2] < 0 ? 4 : 0));
      break;
    case 8: {
      float* sp = g->aux;   // speed, latMid, latRange, lonMid, lonRange
      sp[0] = std::sqrt(g->vel[2] * g->vel[2] + (g->vel[0] * g->vel[0] + g->vel[1] * g->vel[1]));
      const float mag = std::sqrt(g->vel[0] * g->vel[0] + g->vel[2] * g->vel[2]);
      sp[1] = mag < kFltMin ? (g->vel[1] >= 0 ? 1.5707964f : -1.5707964f) : std::atan2(g->vel[1], mag);
      sp[3] = std::fabs(g->vel[0]) < kFltMin ? (g->vel[2] >= 0 ? 1.5707964f : -1.5707964f) : std::atan2(g->vel[2], g->vel[0]);
      sp[2] = cl->param[0];
      if (sp[2] < 0) { sp[2] = -sp[2]; sp[0] = -sp[0]; }
      sp[4] = cl->param[1];
      break;
    }
    default: break;
  }
  if (g->kind & 0x20000) {
    g->type |= 0x800;
    if (AppSrt* s = add_appsrt(g, 0)) { s->xA2 = 1; s->gp = g; }
  }
  // efLib_Cb_PtclAppSRTHook: bank 0's lists 0x96, 0x97, 0x98 and 0x21B give each particle a fixed
  // copy of the transform.
  if (bank == 0 && (id == 0x96 || id == 0x97 || id == 0x98 || id == 0x21B)) g->own_appsrt = true;
  return g;
}

ParticleSystem::Generator* ParticleSystem::generator_attached(int link, int bank, int id, const PsJointRef& joint) {
  Generator* g = generator(link, bank, id);
  if (!g) return nullptr;
  g->jobj = joint;
  g->type |= (g->kind & 0x20000) ? 0x500 : 0x700;
  return g;
}

ParticleSystem::Generator* ParticleSystem::generator_once(int link, int bank, int id, const PsJointRef& joint) {
  Generator* g = generator_attached(link, bank, id, joint);
  if (g) once_.push_back(g);
  return g;
}

// hsd_8039DAD4: a generator's particles for this frame (one per whole unit of its count).
float ParticleSystem::emit_all(Generator* g) {
  if (g->count < 1.0f) return g->count;
  const float vel_copy[3] = {g->vel[0], g->vel[1], g->vel[2]};
  const float speed = std::sqrt(vel_copy[2] * vel_copy[2] + (vel_copy[0] * vel_copy[0] + vel_copy[1] * vel_copy[1]));
  Mtx34 rot;   // identity
  const int shape = g->type & 0xF;
  if ((g->type & 0x100) && g->jobj && (g->type & 0x400) && !(g->kind & 0x30000)) {
    const Mtx34& jm = g->jobj->mtx;
    for (int k = 0; k < 3; ++k) {
      float c[3] = {jm.m[0][k], jm.m[1][k], jm.m[2][k]};
      normalize(c);
      for (int r = 0; r < 3; ++r) rot.m[r][k] = c[r];
    }
    rot.m[0][3] = rot.m[1][3] = rot.m[2][3] = 0;
  }
  if (g->kind & 0x10000) {   // facing the camera
    float look[3] = {eye_[0] - g->pos[0], eye_[1] - g->pos[1], eye_[2] - g->pos[2]};
    normalize(look);
    float up[3] = {up_[0], up_[1], up_[2]};
    normalize(up);
    float x[3];
    cross(up, look, x);
    cross(look, x, up);
    for (int r = 0; r < 3; ++r) { rot.m[r][0] = x[r]; rot.m[r][1] = up[r]; rot.m[r][2] = look[r]; }
  }
  if (shape != 1 && speed > 1.1920929e-7f) {   // turned to the velocity's direction
    float n[3] = {g->vel[0], g->vel[1], g->vel[2]};
    normalize(n);
    const float az = atan2_guarded(n[1], n[2], n[1]);
    const float sz = std::sin(az), cz = std::cos(az);
    const float proj = n[1] * sz + n[2] * cz;
    const float el = atan2_guarded(n[0], proj, n[0]);
    const float se = std::sin(el), ce = std::cos(el);
    Mtx34 t;
    t.m[0][0] = ce;         t.m[0][1] = 0;   t.m[0][2] = se;      t.m[0][3] = 0;
    t.m[1][0] = -sz * se;   t.m[1][1] = cz;  t.m[1][2] = sz * ce; t.m[1][3] = 0;
    t.m[2][0] = -cz * se;   t.m[2][1] = -sz; t.m[2][2] = cz * ce; t.m[2][3] = 0;
    rot = rot * t;
  }
  const float elevation = speed;
  float angle1 = 0, angle3 = 0;
  if (shape == 2) {   // a tornado: the turn as angles
    angle1 = atan2_guarded(rot.m[1][2], rot.m[2][2], rot.m[1][2]);
    const float comb = rot.m[2][2] * std::cos(angle1) + rot.m[1][2] * std::sin(angle1);
    angle3 = atan2_guarded(rot.m[0][2], comb, rot.m[0][2]);
  }
  float cur = 0, step = 0;
  if (g->angle < 0) {   // spread evenly round from a random start
    switch (shape) {
      case 0: case 3: case 4: case 6: case 7: {
        const float lo = g->aux[0], r = randf();
        step = (g->aux[1] - lo) / (float)(int32_t)g->count;
        cur = step * r + lo;
        break;
      }
      default: {
        const float r = randf();
        cur = (float)(3.141592653589793 * (double)r * 2.0);
        step = (float)((2.0 * 3.141592653589793) / (double)(int32_t)g->count);
        break;
      }
    }
  }
  const float zero = 0;
  while (g->count >= 1.0f) {
    float pos[3] = {0, 0, 0}, vel[3] = {0, 0, 0};
    switch (shape) {
      case 0: case 3: case 4: case 6: case 7: {
        float radius, r_len;
        if (g->radius < 0) { r_len = -g->radius; radius = 1; }
        else {
          radius = randf();
          if (shape == 3 || shape == 4) radius = std::sqrt(radius);
          r_len = radius * g->radius;
        }
        float cone;
        switch (shape) {
          case 6:
            if (g->angle < 0) {
              cur += step;
              if (std::fabs(r_len) < kFltMin) cone = g->aux[2] >= 0 ? -g->angle : (float)(3.141592653589793 - g->angle);
              else cone = (float)(1.5707963267948966 - std::atan2(g->aux[2], r_len) - g->angle);
            } else {
              cur = g->aux[0];
              const float r = randf();
              cur = (g->aux[1] - cur) * r + cur;
              if (std::fabs(r_len) < kFltMin) cone = g->aux[2] >= 0 ? g->angle : (float)(3.141592653589793 + g->angle);
              else cone = (float)(g->angle + (1.5707963267948966 - std::atan2(g->aux[2], r_len)));
            }
            break;
          case 7:
            if (g->angle < 0) { cone = (float)(1.5707963267948966 - g->angle); cur += step; }
            else {
              cur = g->aux[0];
              const float r = randf();
              cur = (g->aux[1] - cur) * r + cur;
              cone = (float)(1.5707963267948966 + g->angle);
            }
            break;
          default:
            if (g->angle < 0) { cone = radius * -g->angle; cur += step; }
            else {
              cur = g->aux[0];
              const float r = randf();
              cone = radius * g->angle;
              cur = (g->aux[1] - cur) * r + cur;
            }
            break;
        }
        pos[0] = r_len * std::cos(cur);
        pos[1] = r_len * std::sin(cur);
        if (shape == 6 || shape == 7) {
          pos[2] = randf();
          if (shape == 6) { pos[0] *= 1.0f - pos[2]; pos[1] *= 1.0f - pos[2]; }
          pos[2] *= g->aux[2];
        }
        const float sc = elevation * std::sin(cone);
        vel[0] = sc * std::cos(cur);
        vel[1] = sc * std::sin(cur);
        vel[2] = elevation * std::cos(cone);
        if (shape == 3) for (float& v : vel) v *= radius;
        rot.m[0][3] = rot.m[1][3] = rot.m[2][3] = zero;
        mult(rot, pos, pos);
        for (int k = 0; k < 3; ++k) pos[k] += g->pos[k];
        mult(rot, vel, vel);
        emit(nullptr, g->link, g->bank, g->kind, g->tex_group, g->cmds, g->life, 0, pos, vel, g->size, g->grav, g->fric, g, true);
        break;
      }
      case 1: {   // along a line
        const float r = randf();
        for (int k = 0; k < 3; ++k) pos[k] = r * g->aux[k];
        mult(rot, pos, pos);
        for (int k = 0; k < 3; ++k) pos[k] += g->pos[k];
        mult(rot, vel_copy, vel);
        emit(nullptr, g->link, g->bank, g->kind, g->tex_group, g->cmds, g->life, 0, pos, vel, g->size, g->grav, g->fric, g, true);
        break;
      }
      case 2: {   // a tornado: position worked out each frame from the generator
        const float r_len = g->radius < 0 ? 1.0f : randf();
        if (g->angle < 0) cur += step;
        else { const float r = randf(); cur = (float)(2.0 * (3.141592653589793 * (double)r)); }
        g->aux[0] = elevation;
        const float tvel[3] = {cur, r_len, 0};
        emit(nullptr, g->link, g->bank, g->kind | kTornado, g->tex_group, g->cmds, g->life, 0, pos, tvel, g->size, angle1, angle3, g, true);
        break;
      }
      case 5: {   // in a box
        for (float& p : pos) p = randf();
        auto snap = [](float& v) { v = v > 0.5f ? 1.0f : 0.0f; };
        switch (g->aux_flag) {
          case 1: snap(pos[0]); break;
          case 2: snap(pos[1]); break;
          case 3: { const float r = randf(), a2 = g->aux[0]; if (r > a2 / (a2 + g->aux[1])) snap(pos[1]); else snap(pos[0]); break; }
          case 4: snap(pos[2]); break;
          case 5: { const float r = randf(), a2 = g->aux[0]; if (r > a2 / (a2 + g->aux[2])) snap(pos[2]); else snap(pos[0]); break; }
          case 6: { const float r = randf(), a2 = g->aux[1]; if (r > a2 / (a2 + g->aux[2])) snap(pos[2]); else snap(pos[1]); break; }
          case 7: {
            const float r = randf(), a2 = g->aux[2], b2 = g->aux[1], c2 = g->aux[0];
            const float r0 = 1.0f / (c2 * (b2 + a2) + b2 * a2);
            if (r < r0 * (c2 * b2)) snap(pos[2]);
            else if (r > 1.0f - r0 * (c2 * a2)) snap(pos[1]);
            else snap(pos[0]);
            break;
          }
          default: break;
        }
        for (float& p : pos) p -= 0.5f;
        // xx, xy, xz, yx, yy, yz, zx, zy, zz at aux[3..11]
        const float* a = g->aux + 3;
        const float t[3] = {a[0] * pos[0] + a[3] * pos[1] + a[6] * pos[2], a[1] * pos[0] + a[4] * pos[1] + a[7] * pos[2],
                            a[2] * pos[0] + a[5] * pos[1] + a[8] * pos[2]};
        mult(rot, t, pos);
        for (int k = 0; k < 3; ++k) pos[k] += g->pos[k];
        const float mag = std::sqrt(a[6] * a[6] + a[7] * a[7] + a[8] * a[8]);
        const float s = mag > 0 ? elevation / mag : 0.0f;
        for (int k = 0; k < 3; ++k) vel[k] = a[6 + k] * s;
        mult(rot, vel, vel);
        emit(nullptr, g->link, g->bank, g->kind, g->tex_group, g->cmds, g->life, 0, pos, vel, g->size, g->grav, g->fric, g, true);
        break;
      }
      case 8: {   // over a sphere
        float lat;
        const float r0 = g->aux[2];
        if (r0 == 0.0f || std::fabs(r0 - 3.141592653589793) < 0.001f) {
          lat = randf();
          lat = std::sqrt(lat);
          lat = (float)(1.5707963267948966 * lat);
          if (randf() < 0.5f) lat = (float)(3.141592653589793 - lat);
        } else {
          lat = randf();
          lat = std::sqrt(lat);
          lat = g->aux[2] * lat;
        }
        float lon = randf();
        lon = (float)(2.0 * (3.141592653589793 * (double)lon));
        float r_len;
        if (g->radius < 0) r_len = -g->radius;
        else { r_len = randf(); r_len = std::sqrt(r_len); r_len = g->radius * r_len; }
        const float dir[3] = {std::sin(lat) * std::cos(lon), std::sin(lat) * std::sin(lon), std::cos(lat)};
        float e[3];
        mult(rot, dir, e);
        for (int k = 0; k < 3; ++k) vel[k] = e[k] * g->aux[0];
        if (g->radius >= 0 && g->aux[0] < 0) { const float s = r_len / g->radius; for (float& v : vel) v *= s; }
        for (int k = 0; k < 3; ++k) pos[k] = r_len * e[k] + g->pos[k];
        emit(nullptr, g->link, g->bank, g->kind, g->tex_group, g->cmds, g->life, 0, pos, vel, g->size, g->grav, g->fric, g, true);
        break;
      }
      default: break;   // custom shapes (hsd_804D78E8): Melee has none
    }
    g->count -= 1.0f;
  }
  return g->count;
}

// hsd_8039EE24.
void ParticleSystem::update_generators(uint32_t mask) {
  for (Generator* g : once_) {
    if (!g->live) continue;
    turn_by_joint(g);
    g->jobj.reset();
  }
  once_.clear();
  Generator* gen = gens_;
  cursor_ = nullptr;
  while (gen) {
    if ((mask & (1u << (gen->link + 16))) || (gen->kind & 0x800)) { cursor_ = gen; gen = gen->next; continue; }
    follow_joint(gen);
    if (gen->random < 0) gen->count -= gen->random;
    else gen->count += gen->random * randf();
    if (gen->count >= 1.0f) gen->count = emit_all(gen);
    if (gen->gen_life != 0 && --gen->gen_life == 0) {
      cursor_ = remove(gen, cursor_);
      gen = cursor_ ? cursor_->next : gens_;
      continue;
    }
    cursor_ = gen;
    gen = gen->next;
  }
}

void ParticleSystem::step() {
  update_particles(0x20000u | 0x40000u);   // efLib_particles_proc_main
  update_generators(0x20000u | 0x40000u);
  update_particles(0x10000u);              // efLib_particles_proc_aux
  update_generators(0x10000u);
}

// particleSort, for every link: the cut-out particles first (by sort bucket), then the rest.
void ParticleSystem::sort() {
  for (int link = 0; link < kLinks; ++link) {
    Particle* p = heads_[link];
    if (!p) { xlu_[link] = nullptr; continue; }
    struct Bucket { Particle* head = nullptr; Particle* tail = nullptr; } b[16];
    auto bucket = [](uint32_t kind) { return (int)((kind >> 25) & 7) + ((kind & kTexEdge) ? 0 : 8); };
    int cur = bucket(p->kind);
    b[cur].head = p;
    Particle* last = p;
    for (Particle* q = p->next; q; q = q->next) {
      if ((last->kind ^ q->kind) & 0x0E000008u) {
        b[cur].tail = last;
        cur = bucket(q->kind);
        if (!b[cur].head) b[cur].head = q;
        else b[cur].tail->next = q;
      }
      last = q;
    }
    b[cur].tail = last;
    Particle* edge_head = nullptr; Particle** edge_link = nullptr;
    Particle* xlu_head = nullptr; Particle** xlu_link = nullptr;
    for (int i = 0; i < 8; ++i) if (b[i].head) { if (!edge_head) edge_head = b[i].head; else *edge_link = b[i].head; edge_link = &b[i].tail->next; }
    for (int i = 8; i < 16; ++i) if (b[i].head) { if (!xlu_head) xlu_head = b[i].head; else *xlu_link = b[i].head; xlu_link = &b[i].tail->next; }
    Particle* head = nullptr;
    if (edge_link) { head = edge_head; *edge_link = xlu_head; }
    if (xlu_link) { if (!head) head = xlu_head; *xlu_link = nullptr; }
    heads_[link] = head;
    xlu_[link] = xlu_head;
  }
}

// ================================================================ drawing (psdisp.c)
namespace {
constexpr uint32_t kVat = 2;              // the vertex format slot the particles use
constexpr uint32_t kTexMtx0 = 30;         // GX_TEXMTX0
constexpr uint32_t kClampBit = 1u << 19;
uint32_t cenv(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return d | (c << 4) | (b << 8) | (a << 12) | kClampBit; }
uint32_t aenv(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return (d << 4) | (c << 7) | (b << 10) | (a << 13) | kClampBit; }
enum : uint32_t { CPREV = 0, C0 = 2, A0 = 3, C1 = 4, A1 = 5, C2 = 6, A2 = 7, TEXC = 8, TEXA = 9, RASC = 10, RASA = 11, CZERO = 15 };
enum : uint32_t { APREV = 0, AA0 = 1, AA1 = 2, AA2 = 3, ATEXA = 4, ARASA = 5, AZERO = 7 };
// The billboard's texture coordinates (billboard_tex0_u8), four corners for each flip.
const uint8_t kBillboardST[16][2] = {{0, 1}, {0, 0}, {1, 0}, {1, 1}, {1, 1}, {1, 0}, {0, 0}, {0, 1},
                                     {0, 0}, {0, 1}, {1, 1}, {1, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}};

struct Vertex { float p[3]; uint8_t c[4]; float st[2]; };

class Emitter {
public:
  explicit Emitter(Canvas& c) : c_(c) {}
  // Vertex layout: colour and texture coordinates or not.
  void format(bool color, bool tex) {
    if (have_format_ && color == color_ && tex == tex_) return;
    have_format_ = true; color_ = color; tex_ = tex;
    c_.cp(0x50, (1u << 9) | (color ? (1u << 13) : 0u));          // position direct, colour 0 direct
    c_.cp(0x60, tex ? 1u : 0u);                                     // texture coordinate 0 direct
    c_.cp((uint8_t)(0x70 + kVat), 1u | (4u << 1) | (1u << 13) | (5u << 14) | (1u << 21) | (4u << 22) | (1u << 30));
    c_.cp((uint8_t)(0x80 + kVat), 1u << 31);
    c_.cp((uint8_t)(0x90 + kVat), 0);
  }
  void draw(uint8_t primitive, const Vertex* v, size_t n) {
    std::vector<uint8_t> b;
    b.reserve(3 + n * 24);
    b.push_back((uint8_t)(primitive | kVat));
    b.push_back((uint8_t)(n >> 8));
    b.push_back((uint8_t)n);
    auto f = [&](float x) { uint32_t u; std::memcpy(&u, &x, 4); b.push_back((uint8_t)(u >> 24)); b.push_back((uint8_t)(u >> 16)); b.push_back((uint8_t)(u >> 8)); b.push_back((uint8_t)u); };
    for (size_t i = 0; i < n; ++i) {
      f(v[i].p[0]); f(v[i].p[1]); f(v[i].p[2]);
      if (color_) for (int k = 0; k < 4; ++k) b.push_back(v[i].c[k]);
      if (tex_) { f(v[i].st[0]); f(v[i].st[1]); }
    }
    c_.raw(b.data(), b.size());
  }
  void matrix(int index) {   // GX_PNMTX0 (the view) or GX_PNMTX1 (identity: positions already in view space)
    const uint32_t m = (uint32_t)index * 3u | (kTexMtx0 << 6);
    c_.cp(0x30, m);
    c_.xf1(0x1018, m);
  }
private:
  Canvas& c_;
  bool have_format_ = false, color_ = false, tex_ = false;
};

// getColorPrimEnv / getColorMatAmb: a timed colour as it stands between its start and its target.
void color_now(const uint8_t from[4], const uint8_t target[4], uint16_t remain, uint16_t count, uint8_t out[4]) {
  if (!count) { std::memcpy(out, from, 4); return; }
  const int scale = 65536 * remain / count;
  for (int k = 0; k < 4; ++k) out[k] = (uint8_t)((((int)target[k] << 16) + ((int)from[k] - (int)target[k]) * scale) >> 16);
}
}  // namespace

void ParticleSystem::draw(Canvas& c, const View3D& v, uint32_t links) {
  bool any = false;
  for (int l = 0; l < kLinks; ++l) if ((links & (1u << l)) && heads_[l]) any = true;
  if (!any) return;
  ++frame_;   // what is kept of the camera's view (AppSrt::vm) is this drawing's
  c.begin_3d();
  setup_view_3d(c, v);
  Emitter out(c);
  // ---- the frame's common state (psDispParticles' setup)
  const Mtx34& vmtx = v.view;
  const Mtx34 rv = vmtx.inverse();
  // The projection as GXGetProjectionv gives it (perspective): x scale and offset, y scale and offset.
  float prj[5] = {0, 1, 0, 1, 0};
  {
    if (v.windowed) {
      prj[1] = 2.0f / (v.right - v.left); prj[2] = (v.right + v.left) / (v.right - v.left);
      prj[3] = 2.0f / (v.top - v.bottom); prj[4] = (v.top + v.bottom) / (v.top - v.bottom);
    } else {
      const float t = std::tan(v.fov_y * kPi / 360.0f), cot = t > 1e-6f ? 1.0f / t : 1.0f;
      prj[1] = cot / v.aspect; prj[2] = 0; prj[3] = cot; prj[4] = 0;
    }
  }
  Mtx34 pv;   // pvmtx: the view and the projection's x and y rows
  for (int k = 0; k < 4; ++k) {
    pv.m[0][k] = prj[1] * vmtx.m[0][k] + prj[2] * vmtx.m[2][k];
    pv.m[1][k] = prj[3] * vmtx.m[1][k] + prj[4] * vmtx.m[2][k];
    pv.m[2][k] = vmtx.m[2][k];
  }
  // The billboard's corner directions (psUpdateBillboardAxes): right + up and right - up, world space.
  const float bb[6] = {rv.m[0][0] + rv.m[0][1], rv.m[0][0] - rv.m[0][1], rv.m[1][0] + rv.m[1][1],
                       rv.m[1][0] - rv.m[1][1], rv.m[2][0] + rv.m[2][1], rv.m[2][0] - rv.m[2][1]};
  {
    const float m0[12] = {vmtx.m[0][0], vmtx.m[0][1], vmtx.m[0][2], vmtx.m[0][3], vmtx.m[1][0], vmtx.m[1][1],
                          vmtx.m[1][2], vmtx.m[1][3], vmtx.m[2][0], vmtx.m[2][1], vmtx.m[2][2], vmtx.m[2][3]};
    c.xff(0x0000, m0, 12);   // GX_PNMTX0
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    c.xff(3 * 4, id, 12);    // GX_PNMTX1
  }
  // psSetupTevCommon: three stages, each adding and clamping into PREV; swap tables as they are.
  for (uint32_t i = 0; i < 8; ++i) {
    const uint32_t swap = (i & 1) ? (2u | (3u << 2)) : (0u | (1u << 2));
    c.bp(0xF6 + i, swap | (0x0Cu << 4) | (0x1Cu << 9) | (0x0Cu << 14) | (0x1Cu << 19));
  }
  for (uint32_t s = 0; s < 3; ++s) c.bp(0x10 + s, 0);
  c.xf1(0x1012, 0);                // no post-transform matrices
  c.xf1(0x1009, 1);                // one colour channel
  c.xf1(0x103F, 1);
  int line_width = 6, point_size = 6;
  // ---- each particle: the cut-out ones (sw 1), then the translucent (sw 2)
  for (int sw = 1; sw <= 2; ++sw) {
    for (int link = 0; link < kLinks; ++link) {
      if (!(links & (1u << link))) continue;
      Particle* pp = sw == 1 ? heads_[link] : xlu_[link];
      for (; pp; pp = pp->next) {
        if (sw == 1 && !(pp->kind & kTexEdge)) break;
        if (pp->size < 1.1920929e-7f) continue;
        // Blending: normal (0) or additive (1).
        const uint32_t blend = (pp->kind >> 22) & 3;
        c.bp(0x41, 1u | (1u << 3) | ((blend == 1 ? 1u : 5u) << 5) | (4u << 8));
        // Alpha compare, as it stands.
        uint8_t a0 = pp->acmp1, a1 = pp->acmp2;
        if (pp->acmp_count) {
          const int scale = (65536 * pp->acmp_remain) / pp->acmp_count;
          a0 = (uint8_t)(((pp->acmp1_target << 16) + scale * (pp->acmp1 - pp->acmp1_target)) >> 16);
          a1 = (uint8_t)(((pp->acmp2_target << 16) + scale * (pp->acmp2 - pp->acmp2_target)) >> 16);
        }
        const uint32_t mode = pp->acmp_mode;
        c.bp(0xF3, a0 | ((uint32_t)a1 << 8) | (((mode >> 3) & 7) << 16) | ((mode & 7) << 19) | (((mode >> 6) & 3) << 22));
        // ---- TEV (psSetupTev): by texture, primary/environment colours and lighting.
        uint32_t tev = pp->kind & 0x80100480u;
        if (tev == 0x80000080u || tev == 0x80u || tev == 0x100080u || tev == 0x80100080u) { pp->kind &= ~0x80u; tev &= ~0x80u; }
        struct St { uint32_t ce, ae; bool tex; };
        St st[3];
        int n = 0;
        switch (tev) {
          case 0x80000000u: st[0] = {cenv(CZERO, C2, RASC, CZERO), aenv(AA2, AZERO, AZERO, AZERO), false};
                            st[1] = {cenv(CZERO, C0, CPREV, CZERO), aenv(AZERO, AA0, APREV, AZERO), false}; n = 2; break;
          case 0x0u: st[0] = {cenv(C0, CZERO, CZERO, CZERO), aenv(AA0, AZERO, AZERO, AZERO), false}; n = 1; break;
          case 0x80000480u: st[0] = {cenv(C1, C0, TEXC, CZERO), aenv(AA1, AA0, ATEXA, AZERO), true};
                            st[1] = {cenv(CZERO, C2, CPREV, CZERO), aenv(AZERO, AA2, APREV, AZERO), true};
                            st[2] = {cenv(CZERO, RASC, CPREV, CZERO), aenv(APREV, AZERO, AZERO, AZERO), true}; n = 3; break;
          case 0x80000400u: st[0] = {cenv(CZERO, C2, RASC, CZERO), aenv(AA2, AZERO, AZERO, AZERO), true};
                            st[1] = {cenv(CZERO, TEXC, CPREV, CZERO), aenv(AZERO, ATEXA, APREV, AZERO), true}; n = 2; break;
          case 0x400u:
          case 0x480u: st[0] = {cenv(C1, C0, TEXC, CZERO), aenv(AA1, AA0, ATEXA, AZERO), true}; n = 1; break;
          case 0x100400u: st[0] = {cenv(CZERO, TEXC, RASC, CZERO), aenv(AZERO, ATEXA, ARASA, AZERO), true}; n = 1; break;
          case 0x100480u: st[0] = {cenv(C1, C0, TEXC, CZERO), aenv(AA1, AA0, ATEXA, AZERO), true};
                          st[1] = {cenv(CPREV, CZERO, CZERO, CZERO), aenv(AZERO, ARASA, APREV, AZERO), true}; n = 2; break;
          case 0x80100400u: st[0] = {cenv(CZERO, C2, RASC, CZERO), aenv(AZERO, AA2, ARASA, AZERO), true};
                            st[1] = {cenv(CZERO, TEXC, CPREV, CZERO), aenv(AZERO, ATEXA, APREV, AZERO), true}; n = 2; break;
          case 0x80100480u: st[0] = {cenv(C1, C0, TEXC, CZERO), aenv(AA1, AA0, ATEXA, AZERO), true};
                            st[1] = {cenv(CZERO, C2, CPREV, CZERO), aenv(AZERO, AA2, APREV, AZERO), true};
                            st[2] = {cenv(CZERO, RASC, CPREV, CZERO), aenv(AZERO, ARASA, APREV, AZERO), true}; n = 3; break;
          case 0x100000u: st[0] = {cenv(RASC, CZERO, CZERO, CZERO), aenv(ARASA, AZERO, AZERO, AZERO), false}; n = 1; break;
          case 0x80100000u: st[0] = {cenv(CZERO, C2, RASC, CZERO), aenv(AZERO, AA2, ARASA, AZERO), false};
                            st[1] = {cenv(CZERO, C0, CPREV, CZERO), aenv(AZERO, AA0, APREV, AZERO), false}; n = 2; break;
          default: st[0] = {cenv(C0, CZERO, CZERO, CZERO), aenv(AA0, AZERO, AZERO, AZERO), false}; n = 1; break;
        }
        const bool textured = st[0].tex;
        for (int s = 0; s < n; ++s) { c.bp(0xC0 + 2 * (uint32_t)s, st[s].ce); c.bp(0xC1 + 2 * (uint32_t)s, st[s].ae); }
        auto order = [&](int s) -> uint32_t {
          if (s >= n) return 7u | (7u << 3) | (7u << 7);
          return st[s].tex ? (0u | (0u << 3) | (1u << 6) | (0u << 7)) : (7u | (7u << 3) | (0u << 7));
        };
        c.bp(0x28, order(0) | (order(1) << 12));
        c.bp(0x29, order(2) | (order(3) << 12));
        // ---- the colour channel (setupChanCtrl, setupChanReg)
        const uint32_t chan = pp->kind & (kDispLighting | kTrail);
        uint32_t color_ctrl = 0, alpha_ctrl = 0;
        if (chan == kTrail) { color_ctrl = 1u | (1u << 6); alpha_ctrl = 1u | (1u << 6); }
        else if (chan & kDispLighting) {
          color_ctrl = (1u << 1) | (0xFu << 2);   // lit by the lights the models left loaded
          alpha_ctrl = (chan & kTrail) ? (1u | (1u << 6)) : 0u;
        }
        c.xf1(0x100E, color_ctrl);
        c.xf1(0x1010, alpha_ctrl);
        uint8_t prim[4], env[4];
        color_now(pp->prim, pp->prim_target, pp->prim_remain, pp->prim_count, prim);
        color_now(pp->env, pp->env_target, pp->env_remain, pp->env_count, env);
        uint8_t mat[4] = {pp->mat_rgb, pp->mat_rgb, pp->mat_rgb, pp->mat_a}, amb[4] = {pp->amb_rgb, pp->amb_rgb, pp->amb_rgb, pp->amb_a};
        if (pp->mat_count) {
          const int scale = 65536 * pp->mat_remain / pp->mat_count;
          mat[0] = mat[1] = mat[2] = (uint8_t)(((pp->mat_rgb_target << 16) + (pp->mat_rgb - pp->mat_rgb_target) * scale) >> 16);
          mat[3] = (uint8_t)(((pp->mat_a_target << 16) + (pp->mat_a - pp->mat_a_target) * scale) >> 16);
        }
        if (pp->amb_count) {
          const int scale = 65536 * pp->amb_remain / pp->amb_count;
          amb[0] = amb[1] = amb[2] = (uint8_t)(((pp->amb_rgb_target << 16) + (pp->amb_rgb - pp->amb_rgb_target) * scale) >> 16);
          amb[3] = (uint8_t)(((pp->amb_a_target << 16) + (pp->amb_a - pp->amb_a_target) * scale) >> 16);
        }
        if (pp->kind & kDispLighting) {
          uint8_t chan_mat[4] = {255, 255, 255, 255};
          if (!(pp->kind & kPrimEnv)) {
            std::memcpy(chan_mat, prim, 4);
            for (int k = 0; k < 3; ++k) amb[k] = (uint8_t)((amb[k] * prim[k]) >> 8);
          }
          c.xf1(0x100C, (uint32_t)chan_mat[0] << 24 | (uint32_t)chan_mat[1] << 16 | (uint32_t)chan_mat[2] << 8 | 0xFF);
          c.xf1(0x100A, (uint32_t)amb[0] << 24 | (uint32_t)amb[1] << 16 | (uint32_t)amb[2] << 8 | 0xFF);
        } else {
          c.xf1(0x100C, 0xFFFFFFFFu);
          c.xf1(0x100A, 0xFFFFFFFFu);
        }
        // ---- TEV registers (setupTevReg): 0 the primary colour, 1 the environment, 2 the material.
        auto tev_reg = [&](uint32_t reg, const uint8_t col[4]) {
          c.bp(0xE0 + 2 * reg, col[0] | ((uint32_t)col[3] << 12));
          c.bp(0xE1 + 2 * reg, col[2] | ((uint32_t)col[1] << 12));
        };
        const uint8_t black[4] = {0, 0, 0, 0};
        tev_reg(1, prim);
        tev_reg(2, (pp->kind & kPrimEnv) ? env : black);
        if (pp->kind & kDispLighting) {
          if (!(pp->kind & kPrimEnv)) mat[3] = (uint8_t)((mat[3] * prim[3]) >> 8);
          tev_reg(3, mat);
        }
        // Depth: tested; written by the cut-out particles only. Z compare after texturing.
        c.bp(0x40, 1u | (3u << 1) | ((pp->kind & kTexEdge) ? (1u << 4) : 0u));
        // Fog: the scene's, for particles that ask for it.
        set_fog_3d(c, (pp->kind & kDispFog) ? v.fog : nullptr, v.near_z, v.far_z);
        // ---- the texture
        const ParticleBank::TexGroup* tg = textured ? tex_group(pp->bank, pp->tex_group) : nullptr;
        bool tex_ok = false;
        if (tg && (pp->kind & kDispTexture) && pp->pose < tg->images.size() && tg->images[pp->pose] && banks_[pp->bank]) {
          const uint32_t base = banks_[pp->bank]->base();
          const bool ms = (pp->kind & kMirrorS) != 0, mt = (pp->kind & kMirrorT) != 0;
          // The texture matrix: mirrored repeats double the coordinates.
          const float tm[12] = {ms ? 2.0f : 1.0f, 0, 0, 0, 0, mt ? 2.0f : 1.0f, 0, mt ? 1.0f : 0.0f, 0, 0, 1, 0};
          c.xff((uint16_t)(kTexMtx0 * 4), tm, 12);
          c.xf1(0x1040, 5u << 7);   // ST from TEX0 through its matrix
          c.xf1(0x1050, 61u);
          const bool nearest = (pp->kind & kTexInterpNear) != 0;
          const uint32_t wrap = (ms ? 2u : 0u) | ((mt ? 2u : 0u) << 2);
          c.bp(0x80, wrap | ((nearest ? 0u : 1u) << 4) | ((nearest ? 0u : 4u) << 5));
          c.bp(0x84, 0);
          c.bp(0x88, (tg->width - 1) | ((tg->height - 1) << 10) | (tg->fmt << 20));
          c.bp(0x8C, (3u << 15) | (3u << 18));
          c.bp(0x90, 0x4000u | (3u << 15) | (3u << 18));
          c.bp(0x94, (base + tg->images[pp->pose]) >> 5);
          if (tg->fmt == 8 || tg->fmt == 9) {
            uint32_t pal = 0;
            if (!tg->palettes.empty()) {
              size_t i = pp->pal != 0xFF ? pp->pal : !(pp->kind & kComTlut) ? pp->pose : 0;
              if (i >= tg->palettes.size()) i = 0;
              pal = tg->palettes[i];
            }
            if (pal) {
              const uint32_t entries = tg->fmt == 8 ? 16u : 256u, tmem = 0x100;
              c.bp(0x64, c.palette_address(base + pal, entries) >> 5);
              c.bp(0x65, tmem | (((entries + 15) / 16) << 10));
              c.bp(0x98, tmem | (tg->tlut_fmt << 10));
            }
          }
          c.bp(0x30, (tg->width - 1) | (1u << 18) | (1u << 19));   // with point and line texture offsets
          c.bp(0x31, tg->height - 1);
          tex_ok = true;
        }
        const uint32_t ntex = tex_ok ? 1u : 0u;
        c.xf1(0x103F, ntex);
        c.bp(0x00, ntex | (1u << 4) | ((uint32_t)(n - 1) << 10) | (1u << 14));   // one channel, back faces culled
        const bool use_tex = tex_ok && (pp->kind & kDispTexture);
        // ---- the geometry
        uint8_t trail_col[4];
        if ((pp->kind & (kDispLighting | kPrimEnv)) & kPrimEnv) { trail_col[0] = trail_col[1] = trail_col[2] = trail_col[3] = 0xFF; }
        else std::memcpy(trail_col, prim, 4);
        const uint32_t flip = (pp->kind >> 16) & 0xC;
        Vertex q[4];
        auto corner = [&](Vertex& vx, float x, float y, float z, int k, uint8_t alpha) {
          vx.p[0] = x; vx.p[1] = y; vx.p[2] = z;
          std::memcpy(vx.c, trail_col, 3);
          vx.c[3] = alpha;
          vx.st[0] = kBillboardST[flip + (uint32_t)k][0];
          vx.st[1] = kBillboardST[flip + (uint32_t)k][1];
        };
        const uint8_t tail_alpha = (uint8_t)((float)trail_col[3] * pp->trail);
        auto prev_pos = [&](float out_prev[3]) {
          if (pp->kind & kTornado) {
            // calcTornadoLastPos
            Generator* gp = pp->gen;
            if (!gp) { std::memcpy(out_prev, pp->pos, 12); return; }
            const float sa = std::sin(pp->grav), sb = std::sin(pp->fric), ca = std::cos(pp->grav), cb = std::cos(pp->fric);
            const float vz0 = pp->vel[2] - gp->aux[0], vx0 = pp->vel[0] - gp->grav;
            float r = std::fabs(gp->radius) + vz0 * std::tan(std::fabs(gp->angle));
            r *= pp->vel[1];
            const float px = r * std::cos(vx0), py = r * std::sin(vx0), pz = vz0;
            out_prev[0] = px * cb + pz * sb + gp->pos[0];
            out_prev[1] = -px * sa * sb + py * ca + pz * sa * cb + gp->pos[1];
            out_prev[2] = -px * ca * sb - py * sa + pz * ca * cb + gp->pos[2];
          } else {
            for (int k = 0; k < 3; ++k) out_prev[k] = pp->pos[k] - pp->vel[k];
          }
        };
        if (pp->kind & kDispPoint) {
          // Points and lines (psDispSubPoint, psDispSubPointTrail, psDispSubAPPSRTPoint): one at a time.
          const int w = v.pixel_width(pp->size > 42.5f ? 255 : (int)(6.0f * pp->size));
          float cur[3], prv[3];
          prev_pos(prv);
          std::memcpy(cur, pp->pos, sizeof cur);
          if (pp->appsrt) {
            Mtx34 m = vmtx * Mtx34::srt(pp->appsrt->scale, pp->appsrt->rot, pp->appsrt->translate);
            mult(m, cur, cur);
            mult(m, prv, prv);
            out.matrix(1);
          } else {
            out.matrix(0);
          }
          if (pp->kind & kTrail) {
            line_width = w;
            c.bp(0x22, (uint32_t)line_width | ((uint32_t)point_size << 8) | (1u << 16) | (1u << 19));
            Vertex l[2];
            corner(l[0], prv[0], prv[1], prv[2], 0, tail_alpha);
            corner(l[1], cur[0], cur[1], cur[2], 1, trail_col[3]);
            l[0].st[0] = 0; l[0].st[1] = 0; l[1].st[0] = 1; l[1].st[1] = 0;   // index 0 and 1 of the billboard array
            out.format(true, use_tex);
            out.draw(0xA8, l, 2);
          } else {
            point_size = w;
            c.bp(0x22, (uint32_t)line_width | ((uint32_t)point_size << 8) | (1u << 16) | (1u << 19));
            Vertex p1;
            corner(p1, cur[0], cur[1], cur[2], 1, 255);
            out.format(false, use_tex);
            out.draw(0xB8, &p1, 1);
          }
          continue;
        }
        if (pp->appsrt) {
          // ---- psDispSubAppSRT: in its transform's space, drawn in view space.
          AppSrt* s = pp->appsrt;
          if (s->frame != frame_) {
            if (s->status != kStatusStill) s->mmtx = Mtx34::srt(s->scale, s->rot, s->translate);
            if (s->status == kStatusOnce) s->status = kStatusStill;
            s->vm = vmtx * s->mmtx;
            s->sx = std::sqrt(s->vm.m[0][0] * s->vm.m[0][0] + s->vm.m[1][0] * s->vm.m[1][0] + s->vm.m[2][0] * s->vm.m[2][0]);
            s->sy = std::sqrt(s->vm.m[0][1] * s->vm.m[0][1] + s->vm.m[1][1] * s->vm.m[1][1] + s->vm.m[2][1] * s->vm.m[2][1]);
            if (s->xA2) {
              Mtx34 t;
              t.m[0][3] = s->translate[0]; t.m[1][3] = s->translate[1]; t.m[2][3] = s->translate[2];
              t = vmtx * t;
              float sc[3];
              matrix_scale(t, sc);
              Mtx34 o;
              o.m[0][0] = sc[0]; o.m[1][1] = sc[1]; o.m[2][2] = sc[2];
              o.m[0][3] = t.m[0][3]; o.m[1][3] = t.m[1][3]; o.m[2][3] = t.m[2][3];
              s->vm = o;
            }
            s->frame = frame_;
          }
          const Mtx34& m = s->vm;
          float cur[3], prv[3];
          mult(m, pp->pos, cur);
          prev_pos(prv);
          mult(m, prv, prv);
          const float xe = s->sx * pp->size, ye = s->sy * pp->size;
          float ax = xe, ay = ye, bx = xe, by = -ye;   // the billboard's corner directions
          float angle;
          if (pp->kind & (kTrail | kDirVec)) {
            float vf1, vf2;
            float pv_prev[3];
            prev_pos(pv_prev);
            // Its direction on the screen.
            const float r0x = prj[1] * m.m[0][0] + prj[2] * m.m[2][0], r0y = prj[1] * m.m[0][1] + prj[2] * m.m[2][1],
                        r0z = prj[1] * m.m[0][2] + prj[2] * m.m[2][2], r0w = prj[1] * m.m[0][3] + prj[2] * m.m[2][3];
            const float r1x = prj[3] * m.m[1][0] + prj[4] * m.m[2][0], r1y = prj[3] * m.m[1][1] + prj[4] * m.m[2][1],
                        r1z = prj[3] * m.m[1][2] + prj[4] * m.m[2][2], r1w = prj[3] * m.m[1][3] + prj[4] * m.m[2][3];
            const float w0 = m.m[2][3] + (m.m[2][2] * pp->pos[2] + (m.m[2][0] * pp->pos[0] + m.m[2][1] * pp->pos[1]));
            const float w1 = m.m[2][3] + (m.m[2][2] * pv_prev[2] + (m.m[2][0] * pv_prev[0] + m.m[2][1] * pv_prev[1]));
            if (w0 == 0.0f || w1 == 0.0f) continue;
            const float i0 = -1.0f / w0, i1 = -1.0f / w1;
            vf1 = i0 * (r0w + (r0z * pp->pos[2] + (r0x * pp->pos[0] + r0y * pp->pos[1]))) -
                  i1 * (r0w + (r0z * pv_prev[2] + (r0x * pv_prev[0] + r0y * pv_prev[1])));
            vf2 = i0 * (r1w + (r1z * pp->pos[2] + (r1x * pp->pos[0] + r1y * pp->pos[1]))) -
                  i1 * (r1w + (r1z * pv_prev[2] + (r1x * pv_prev[0] + r1y * pv_prev[1])));
            angle = std::fabs(vf2) < kFltMin ? (-vf1 >= 0.0f ? 1.5707964f : -1.5707964f) : std::atan2(-vf1, vf2);
            if (pp->kind & kDirVec) angle += pp->rotate;
          } else {
            angle = pp->rotate;
          }
          if (std::fabs(angle) > 0.01) {
            const float cs = std::cos(angle), sn = std::sin(angle);
            float ox = ax; ax = cs * ax - sn * ay; ay = sn * ox + cs * ay;
            ox = bx; bx = cs * bx - sn * by; by = sn * ox + cs * by;
          }
          out.matrix(1);
          if (pp->kind & kTrail) {
            corner(q[0], -ax + prv[0], -ay + prv[1], prv[2], 0, tail_alpha);
            corner(q[1], -bx + cur[0], -by + cur[1], cur[2], 1, trail_col[3]);
            corner(q[2], ax + cur[0], ay + cur[1], cur[2], 2, trail_col[3]);
            corner(q[3], bx + prv[0], by + prv[1], prv[2], 3, tail_alpha);
            out.format(true, use_tex);
          } else {
            corner(q[0], -ax + cur[0], -ay + cur[1], cur[2], 0, 255);
            corner(q[1], -bx + cur[0], -by + cur[1], cur[2], 1, 255);
            corner(q[2], ax + cur[0], ay + cur[1], cur[2], 2, 255);
            corner(q[3], bx + cur[0], by + cur[1], cur[2], 3, 255);
            out.format(false, use_tex);
          }
          out.draw(0x80, q, 4);
          continue;
        }
        // ---- psDispSub: a billboard in world space.
        float rx = bb[0] * pp->size, ux = bb[1] * pp->size, ry = bb[2] * pp->size, uy = bb[3] * pp->size, rz = bb[4] * pp->size,
              uz = bb[5] * pp->size;
        float angle;
        if (pp->kind & (kTrail | kDirVec)) {
          float sx, sy;
          float prv[3];
          prev_pos(prv);
          const float w0 = vmtx.m[2][3] + (vmtx.m[2][2] * pp->pos[2] + (vmtx.m[2][0] * pp->pos[0] + vmtx.m[2][1] * pp->pos[1]));
          const float w1 = vmtx.m[2][3] + (vmtx.m[2][2] * prv[2] + (vmtx.m[2][0] * prv[0] + vmtx.m[2][1] * prv[1]));
          if (w0 == 0.0f || w1 == 0.0f) continue;
          const float i0 = -1.0f / w0, i1 = -1.0f / w1;
          sx = i0 * (pv.m[0][3] + (pv.m[0][2] * pp->pos[2] + (pv.m[0][0] * pp->pos[0] + pv.m[0][1] * pp->pos[1]))) -
               i1 * (pv.m[0][3] + (pv.m[0][2] * prv[2] + (pv.m[0][0] * prv[0] + pv.m[0][1] * prv[1])));
          sy = i0 * (pv.m[1][3] + (pv.m[1][2] * pp->pos[2] + (pv.m[1][0] * pp->pos[0] + pv.m[1][1] * pp->pos[1]))) -
               i1 * (pv.m[1][3] + (pv.m[1][2] * prv[2] + (pv.m[1][0] * prv[0] + pv.m[1][1] * prv[1])));
          angle = std::fabs(sy) < kFltMin ? (sx >= 0.0f ? 1.5707964f : -1.5707964f) : std::atan2(sx, sy);
          if (pp->kind & kDirVec) angle += pp->rotate;
        } else {
          angle = pp->rotate;
        }
        if (std::fabs(angle) > 0.01) {
          const float axis[3] = {ry * uz - rz * uy, rz * ux - rx * uz, rx * uy - ry * ux};
          const Mtx34 r = rot_axis(axis, angle);
          const float R[3] = {rx, ry, rz}, U[3] = {ux, uy, uz};
          rx = r.m[0][2] * R[2] + (r.m[0][0] * R[0] + r.m[0][1] * R[1]);
          ry = r.m[1][2] * R[2] + (r.m[1][0] * R[0] + r.m[1][1] * R[1]);
          rz = r.m[2][2] * R[2] + (r.m[2][0] * R[0] + r.m[2][1] * R[1]);
          ux = r.m[0][2] * U[2] + (r.m[0][0] * U[0] + r.m[0][1] * U[1]);
          uy = r.m[1][2] * U[2] + (r.m[1][0] * U[0] + r.m[1][1] * U[1]);
          uz = r.m[2][2] * U[2] + (r.m[2][0] * U[0] + r.m[2][1] * U[1]);
        }
        out.matrix(0);
        const float x = pp->pos[0], y = pp->pos[1], z = pp->pos[2];
        if (pp->kind & kTrail) {
          float prv[3];
          prev_pos(prv);
          corner(q[0], prv[0] - rx, prv[1] - ry, prv[2] - rz, 0, tail_alpha);
          corner(q[1], x - ux, y - uy, z - uz, 1, trail_col[3]);
          corner(q[2], x + rx, y + ry, z + rz, 2, trail_col[3]);
          corner(q[3], prv[0] + ux, prv[1] + uy, prv[2] + uz, 3, tail_alpha);
          out.format(true, use_tex);
        } else {
          corner(q[0], x - rx, y - ry, z - rz, 0, 255);
          corner(q[1], x - ux, y - uy, z - uz, 1, 255);
          corner(q[2], x + rx, y + ry, z + rz, 2, 255);
          corner(q[3], x + ux, y + uy, z + uz, 3, 255);
          out.format(false, use_tex);
        }
        out.draw(0x80, q, 4);
      }
    }
  }
  c.end_3d();
}

}  // namespace launcher
