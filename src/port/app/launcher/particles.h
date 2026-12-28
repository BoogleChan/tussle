// Melee's particle system (HSD's "ps": generators that emit particles, each particle running a small
// script of commands), ported from the decomp's sysdolphin/baselib particle.c, generator.c,
// psappsrt.c, psdisp.c and psdisptev.c so the launcher's replay preview shows the game's own effects
// (hit sparks first): the same banks of command lists and textures from the disc (EfCoData.dat's
// effCommonDataTable...), stepped a frame at a time as the game steps them, and drawn with the same
// GX state through the same command processor (gx_core) the game feeds.
//
// Kept as the game has it, because the order things happen in decides what is drawn: the particle
// and generator lists are linked lists with the game's insertion rules (a child goes in right after
// its parent and runs in the same frame; a new generator goes after the one being updated), the lists
// are sorted for drawing once a frame (which reorders them for the next frame's update), and the
// random numbers come from HSD_Randf's generator.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "canvas.h"
#include "hsd_model.h"
#include "menu_art.h"

namespace launcher {

// A joint a generator is attached to (an HSD_JObj as the particle system sees it): its world
// matrix, and the root of its tree (some effects copy the root's rotation and scale into a
// generator). Whoever owns the joint keeps the matrix current; generators hold a reference, so
// after the owner is gone the joint stays where it last was (as an HSD_JObj kept alive by its
// reference count).
struct PsJoint {
  Mtx34 mtx;
  float root_rot[3] = {0, 0, 0}, root_scale[3] = {1, 1, 1}, root_pos[3] = {0, 0, 0};
};
using PsJointRef = std::shared_ptr<PsJoint>;

// One bank of particle data (psInitDataBank): command lists (each a generator's settings and its
// particles' script) and texture groups, read from an effect data table (EffectDataTable: the
// command bank and the texture bank, each a block of words and offsets into itself).
class ParticleBank {
public:
  struct CmdList {
    uint16_t type = 0, tex_group = 0, gen_life = 0, life = 0;
    uint32_t kind = 0;
    float grav = 0, fric = 0, vel[3] = {0, 0, 0}, radius = 0, angle = 0, random = 0, size = 0, param[3] = {0, 0, 0};
    const uint8_t* cmds = nullptr;   // the script (in the bank's copy of the archive)
  };
  struct TexGroup {
    uint32_t fmt = 0, tlut_fmt = 0, width = 0, height = 0;
    uint16_t palnum = 0, palflag = 0;
    std::vector<uint32_t> images;     // archive offsets, 0 none
    std::vector<uint32_t> palettes;   // archive offsets, 0 none (C4/C8)
  };

  // The table at `table` in `archive` (its command bank pointer at +0, texture bank at +4);
  // `base`: where the archive's data is in guest memory (the textures are drawn from there).
  bool load(const Archive& archive, uint32_t table, uint32_t base);
  // The same from the two banks themselves (a stage file's map_ptcl and map_texg).
  bool load_banks(const Archive& archive, uint32_t cmd, uint32_t tex, uint32_t base);
  bool loaded() const { return !lists_.empty(); }
  int count() const { return (int)lists_.size(); }
  const CmdList* list(int i) const {
    i -= first_;
    return i >= 0 && i < (int)lists_.size() && lists_[(size_t)i].cmds ? &lists_[(size_t)i] : nullptr;
  }
  const TexGroup* tex_group(int i) const { return i >= 0 && i < (int)groups_.size() && groups_[(size_t)i].images.size() ? &groups_[(size_t)i] : nullptr; }
  uint32_t base() const { return base_; }

private:
  std::vector<uint8_t> data_;   // the archive's data, with a tail of END commands after it
  std::vector<CmdList> lists_;   // from id first_ on (a character's bank starts at its bank number x 1000)
  int first_ = 0;
  std::vector<TexGroup> groups_;
  uint32_t base_ = 0;
};

class ParticleSystem {
public:
  static constexpr int kBanks = 65, kLinks = 16;

  struct Generator;
  struct AppSrt {   // HSD_psAppSRT: a transform shared by a generator and its particles
    Generator* gp = nullptr;
    float translate[3] = {0, 0, 0}, rot[3] = {0, 0, 0}, scale[3] = {1, 1, 1};
    uint8_t status = 0;
    uint32_t frame = 0;   // the drawing `vm`, `sx` and `sy` are of (frameNum)
    uint16_t used = 0;
    Mtx34 mmtx;             // its SRT
    Mtx34 vm;               // view x mmtx, once a drawn frame (+0x64..+0x90)
    float sx = 0, sy = 0;   // the lengths of vm's first two columns (+0x94, +0x98)
    uint16_t idnum = 0;
    uint8_t xA2 = 0;        // translation only: drawn at the view's own scale
    bool live = false;
  };
  struct Particle {
    Particle* next = nullptr;
    uint32_t kind = 0;
    uint8_t bank = 0, tex_group = 0, pose = 0, pal = 0xFF;
    uint16_t size_count = 0, prim_count = 0, env_count = 0;
    uint8_t prim[4] = {255, 255, 255, 255}, env[4] = {0, 0, 0, 0};
    uint16_t wait = 0;
    uint8_t loop_count = 0, link = 0;
    uint16_t idnum = 0;
    const uint8_t* cmds = nullptr;
    uint16_t pc = 0, mark = 0, loop_pc = 0, life = 0;
    float vel[3] = {0, 0, 0}, grav = 0, fric = 0, pos[3] = {0, 0, 0}, size = 0, rotate = 0;
    uint16_t acmp_count = 0;
    uint8_t acmp_mode = 0x33, acmp1 = 1, acmp2 = 0xFF, jobj_ofs = 0;
    uint16_t mat_count = 0, amb_count = 0, rot_count = 0;
    float size_target = 0, rot_target = 0;
    uint16_t prim_remain = 0, env_remain = 0;
    uint8_t prim_target[4] = {0, 0, 0, 0}, env_target[4] = {0, 0, 0, 0};
    uint16_t mat_remain = 0, amb_remain = 0, acmp_remain = 0;
    uint8_t acmp1_target = 0, acmp2_target = 0, mat_rgb = 0xFF, mat_a = 0xFF, amb_rgb = 0xFF, amb_a = 0xFF;
    uint8_t mat_rgb_target = 0, mat_a_target = 0, amb_rgb_target = 0, amb_a_target = 0;
    float trail = 1;
    Generator* gen = nullptr;
    AppSrt* appsrt = nullptr;
    bool live = false;
  };
  struct Generator {
    Generator* next = nullptr;
    uint32_t kind = 0;
    float random = 0, count = 0;
    PsJointRef jobj;
    uint16_t gen_life = 0, type = 0;
    uint8_t bank = 0, link = 0, tex_group = 0;
    uint16_t idnum = 0, life = 0;
    const uint8_t* cmds = nullptr;
    float pos[3] = {0, 0, 0}, vel[3] = {0, 0, 0}, grav = 0, fric = 0, size = 0, radius = 0, angle = 0;
    uint32_t num_child = 0;
    AppSrt* appsrt = nullptr;
    bool own_appsrt = false;   // efLib_Cb_PtclAppSRTHook: each particle copies the transform once
    float aux[12] = {};        // the shape's union (disc, line, tornado, rect, cone, sphere)
    uint16_t aux_flag = 0;     // rect's flag
    bool live = false;
  };

  void set_bank(int bank, const ParticleBank* b) { if (bank >= 0 && bank < kBanks) banks_[bank] = b; }
  // Everything gone (generators, particles, transforms); the random seed as given.
  void reset(uint32_t seed = 1);
  // HSD_Randf's generator. The preview seeds it per frame, so a frame looks the same however it was reached.
  void seed(uint32_t s) { seed_ = s; }
  float randf() { seed_ = seed_ * 214013u + 2531011u; return (float)(seed_ >> 16) / 65536.0f; }
  int rand() { seed_ = seed_ * 214013u + 2531011u; return (int)(seed_ >> 16); }
  int randi(int n) { return n * rand() / 65536; }

  // hsd_8039F05C: a generator of command list `id` of `bank`, standing alone.
  Generator* generator(int link, int bank, int id);
  // hsd_8039EFAC: one attached to a joint (its position follows the joint, its emission turns with it).
  Generator* generator_attached(int link, int bank, int id, const PsJointRef& joint);
  // hsd_8039F6CC: the same, the joint's turn applied to it once (the next update) and the joint let go.
  Generator* generator_once(int link, int bank, int id, const PsJointRef& joint);
  // psAddGeneratorAppSRT_begin: a transform of its own for a generator.
  AppSrt* add_appsrt(Generator* g, int status);
  // hsd_8039D4DC: a generator removed (kept while it still has particles).
  void kill(Generator* g);
  // The same for the generator numbered `idnum` (its psGetNewIDNum), if it is still there.
  void kill_id(uint16_t idnum) {
    for (Generator* g = gens_; g; g = g->next) if (g->idnum == idnum) { kill(g); return; }
  }
  // Its particles go with it (the generator's type 0x80, which grLib_801C9874 sets before it).
  void clear_id(uint16_t idnum) { for (Generator* g = gens_; g; g = g->next) if (g->idnum == idnum) g->type |= 0x80; }
  // hsd_8039D580: as kill, for every one hung on `joint`.
  void kill_on(const PsJoint* joint) {
    for (Generator* g = gens_; g;) { Generator* next = g->next; if (joint && g->jobj.get() == joint) kill(g); g = next; }
  }
  // hsd_8039D688: every generator hung on `joint` removed (efLib_DestroyAll walks an effect's joints).
  void kill_attached(const PsJoint* joint);

  // A frame: the particles, then the generators (efLib_particles_proc_main, then _aux).
  void step();
  // The lists sorted for drawing (once a frame, after step: the game draws every frame, and the
  // sort is part of what the next frame's update sees).
  void sort();
  // psDispParticles for the links in `links` (a bit per link): the cut-out particles, then the
  // translucent ones. `eye` and the view's own camera as View3D has it.
  void draw(Canvas& c, const View3D& view, uint32_t links);
  // psCamera: billboarding generators (kind 0x10000) face this eye.
  void set_camera(const float eye[3], const float up[3]) {
    for (int k = 0; k < 3; ++k) { eye_[k] = eye[k]; up_[k] = up[k]; }
  }
  size_t particle_count() const;
  size_t generator_count() const;
  // Every live particle (for tests): position, size, colour as drawn.
  template <class F> void each_particle(F f) const {
    for (int l = 0; l < kLinks; ++l)
      for (const Particle* p = heads_[l]; p; p = p->next) f(*p);
  }

private:
  Particle* new_particle();
  Generator* new_generator();
  AppSrt* new_appsrt(int status, uint16_t idnum);
  int attach(Particle* p, AppSrt* s);
  int attach(Generator* g, AppSrt* s);
  int detach(Particle* p);
  int detach(Generator* g);
  uint16_t new_id();
  const ParticleBank::CmdList* cmd_list(int bank, int id) const;
  const ParticleBank::TexGroup* tex_group(int bank, int group) const;

  Particle* emit(Particle** head, int link, int bank, uint32_t kind, uint16_t tex_group, const uint8_t* cmds, int life,
                 int palflag, const float pos[3], const float vel[3], float size, float grav, float fric, Generator* gp,
                 bool interpret);
  Particle* spawn_child(Particle** head, int link, int bank, int id);
  Particle* interpret(Particle* pp, Particle* prev);
  void spread(Particle* pp, float angle);
  void child_generator(Particle* pp, int idx, int flags);
  void kill_particles_of(Generator* g);
  Generator* remove(Generator* g, Generator* prev);
  void follow_joint(Generator* g);
  void turn_by_joint(Generator* g);
  float emit_all(Generator* g);
  void update_particles(uint32_t mask);
  void update_generators(uint32_t mask);
  void clear_point(Particle* p);

  const ParticleBank* banks_[kBanks] = {};
  uint32_t seed_ = 1;
  Particle* heads_[kLinks] = {};
  Particle* xlu_[kLinks] = {};     // particle_list: where the translucent part of each sorted list starts
  Generator* gens_ = nullptr;      // hsd_804D78FC
  Generator* cursor_ = nullptr;    // hsd_804D78F8: the generator before the one being updated
  std::vector<Generator*> once_;   // hsd_804D78F4
  std::deque<Particle> particles_;
  std::deque<Generator> generators_;
  std::deque<AppSrt> appsrts_;
  std::vector<Particle*> free_particles_;
  std::vector<Generator*> free_generators_;
  std::vector<AppSrt*> free_appsrts_;
  uint16_t next_id_ = 0x100;
  uint32_t frame_ = 123;           // psFrameNum: goes up with every drawing (a second camera, Fountain's reflection, has its own)
  // psPointJObj: points particles mark (command 0xBF) and others steer to.
  bool point_set_[8] = {};
  float point_[8][3] = {};
  float eye_[3] = {0, 0, 1}, up_[3] = {0, 1, 0};
};

}  // namespace launcher
