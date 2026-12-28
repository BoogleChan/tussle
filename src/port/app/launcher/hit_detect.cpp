// Where hits land in a replay (hit_detect.h). The decomp's names: ftaction.c and lbcommand.c (the
// subaction events), ftcoll.c (hitboxes and hurtboxes, the effect each element spawns),
// lbcollision.c (the capsule test that gives the point of contact).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "hit_detect.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace launcher {

namespace {

float as_float(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }
int16_t s16(uint32_t u) { return (int16_t)(uint16_t)u; }

// A hitbox as the action's script leaves it (HitCapsule's fields that matter here).
struct Hitbox {
  bool on = false;
  int group = 0, bone = 0;
  bool common = false, ignore_scale = false;
  float damage = 0, size = 0, offset[3] = {0, 0, 0};
  int element = 0, severity = 0, angle = 0, sound = 1;
  float since = 0;   // the script time it was (re)made at
};

// Words of each event from 10 on (ftAction_803C0870); events 0-9 are lbcommand.c's.
const uint8_t kEventWords[49] = {5, 5, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3,
                                 1, 1, 1, 7, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 1, 4};

// The action's script (ftAction_80073240's loop, from the action's start) run up to animation
// frame `now`: an event waiting for a later frame stops it. Slippi's frame counter is the script's
// frame count (an event at "frame N" has run once the counter reaches N).
// `throw_element`: the element of the damage a throw deals as it lets go (ftAction_80071E04), if the script sets one.
void run_script(const Archive& a, uint32_t script, float now, Hitbox out[4], bool with_thrown = false, int* throw_element = nullptr) {
  for (int i = 0; i < 4; ++i) out[i] = Hitbox{};
  if (!script) return;
  uint32_t pc = script;
  float t = -1.0f;   // (its first step counts a frame at once: ftAction_80073240 in Fighter_ChangeMotionState)
  uint32_t stack[16];
  int sp = 0;
  for (int guard = 0; guard < 4096; ++guard) {
    uint32_t w = 0;
    if (!a.u32(pc, &w)) return;
    const uint32_t op = w >> 26, value = w & 0x3FFFFFFu;
    if (op == 34 && throw_element && ((w >> 23) & 7) == 0) {
      uint32_t w2 = 0;
      if (a.u32(pc + 8, &w2)) *throw_element = (int)((w2 >> 19) & 0xF);
    }
    switch (op) {
      case 0: return;                                          // end
      case 1: t += (float)value; if (t > now) return; pc += 4; continue;   // wait
      case 2: t = std::max(t, (float)value); if (t > now) return; pc += 4; continue;   // wait until
      case 3:                                                  // loop start: return point and count
        if (sp > 13) return;
        stack[sp++] = pc + 4;
        stack[sp++] = value;
        pc += 4;
        continue;
      case 4:                                                  // loop end
        if (sp < 2) return;
        if (--stack[sp - 1] != 0) { pc = stack[sp - 2]; continue; }
        sp -= 2;
        pc += 4;
        continue;
      case 5: {                                                // subroutine
        uint32_t to = 0;
        if (!a.pointer(pc + 4, &to) || sp > 14) return;
        stack[sp++] = pc + 8;
        pc = to;
        continue;
      }
      case 6: if (sp < 1) return; pc = stack[--sp]; continue;  // return
      case 7: { uint32_t to = 0; if (!a.pointer(pc + 4, &to)) return; pc = to; continue; }   // goto
      case 8: return;                                          // wait for the animation's end
      case 9: pc += 4; continue;
      default: break;
    }
    if (op - 10 >= sizeof kEventWords) return;
    const uint32_t words = kEventWords[op - 10];
    uint32_t e[5] = {w, 0, 0, 0, 0};
    for (uint32_t k = 1; k < words && k < 5; ++k) a.u32(pc + 4 * k, &e[k]);
    switch (op) {
      case 11: {   // a hitbox (ftAction_8007121C)
        const bool thrown_only = (e[3] >> 3) & 1;   // hits only with a thrown fighter: not here
        if (thrown_only && !with_thrown) break;
        if (((w >> 23) & 7) >= 4) break;
        Hitbox& h = out[(w >> 23) & 7];
        const int group = (int)((w >> 20) & 7);
        if (!h.on || h.group != group) { h.on = true; h.group = group; h.since = std::max(0.0f, t); }
        h.bone = (int)((w >> 11) & 0xFF);
        h.common = (w >> 10) & 1;
        h.damage = (float)(w & 0x3FF);
        h.size = (float)(e[1] >> 16) / 256.0f;
        h.offset[0] = (float)s16(e[1]) / 256.0f;
        h.offset[1] = (float)s16(e[2] >> 16) / 256.0f;
        h.offset[2] = (float)s16(e[2]) / 256.0f;
        h.ignore_scale = (e[3] >> 2) & 1;
        h.angle = (int)(e[3] >> 23);
        h.element = (int)((e[4] >> 18) & 0x1F);
        h.severity = (int)((e[4] >> 7) & 7);
        h.sound = (int)((e[4] >> 2) & 31);
        break;
      }
      case 12: if (((w >> 23) & 7) < 4) out[(w >> 23) & 7].damage = (float)(w & 0x7FFFFF); break;          // damage
      case 13: if (((w >> 23) & 7) < 4) out[(w >> 23) & 7].size = (float)(w & 0x7FFFFF) / 256.0f; break;   // size
      case 15: if (value < 4) out[value].on = false; break;                           // one removed
      case 16: for (int i = 0; i < 4; ++i) out[i].on = false; break;                  // all removed
      default: break;
    }
    pc += 4 * words;
  }
}

struct Hurtbox { int bone = 0; float a[3] = {0, 0, 0}, b[3] = {0, 0, 0}, radius = 0; };

std::vector<Hurtbox> hurtboxes(const FighterModel& fm) {
  std::vector<Hurtbox> out;
  const Archive& d = fm.data();
  uint32_t ft = 0, table = 0, list = 0, count = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x30, &table) || !d.u32(table, &count) || !d.pointer(table + 4, &list)) return out;
  count = std::min(count, 64u);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = list + 0x28 * i;
    Hurtbox h;
    uint32_t w = 0;
    if (!d.u32(at, &w)) break;
    h.bone = fm.bone_joint((int)w);
    for (uint32_t k = 0; k < 3; ++k) {
      d.u32(at + 0x0C + 4 * k, &w); h.a[k] = as_float(w);
      d.u32(at + 0x18 + 4 * k, &w); h.b[k] = as_float(w);
    }
    d.u32(at + 0x24, &w);
    h.radius = as_float(w);
    out.push_back(h);
  }
  return out;
}

uint32_t script_of(const FighterModel& fm, int state) {
  const int motion = fm.motion_of(state);
  if (motion < 0) return 0;
  const Archive& d = fm.data();
  uint32_t ft = 0, table = 0, script = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x0C, &table) || !d.pointer(table + 0x18u * (uint32_t)motion + 0x0C, &script)) return 0;
  return script;
}

int spark_variant(const FighterModel& fm) {
  const Archive& d = fm.data();
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft, &attrs) || !d.u32(attrs + 0xA0, &w)) return 0;
  return (int)w;
}

// lbColl_80005EBC: the squared distance from `p` to the segment a-b, and where along it.
float segment_distance(const float a[3], const float b[3], const float p[3], float* t) {
  const float d1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
  const float d2[3] = {a[0] - p[0], a[1] - p[1], a[2] - p[2]};
  const float dd = d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2];
  float s = dd > 0 ? -(d1[0] * d2[0] + d1[1] * d2[1] + d1[2] * d2[2]) / dd : 0.0f;
  s = std::clamp(s, 0.0f, 1.0f);
  const float x = d1[0] * s + a[0] - p[0], y = d1[1] * s + a[1] - p[1], z = d1[2] * s + a[2] - p[2];
  *t = s;
  return x * x + y * y + z * z;
}

bool near_zero(float x) { return std::fabs(x) < 1e-5f; }

// lbColl_80006E58: the hit capsule (swept from `h0` to `h1`, radius `hr`) against the hurt capsule
// (`u0`-`u1`, radius `ur` in the bone's own units, `bone` its matrix). `contact`: where they meet
// (between the two closest points, the hurt radius from the hurt axis); `gap`: how far apart they
// are (negative: they overlap). The broad test is left out: the gap answers it.
void capsule_contact(const float h0[3], const float h1[3], const float u0[3], const float u1[3], const Mtx34& bone, float hr, float ur,
                     float contact[3], float* gap) {
  const float hd[3] = {h1[0] - h0[0], h1[1] - h0[1], h1[2] - h0[2]};
  const float ax[3] = {u1[0] - u0[0], u1[1] - u0[1], u1[2] - u0[2]};
  const float off[3] = {h0[0] - u0[0], h0[1] - u0[1], h0[2] - u0[2]};
  const float hit_len = hd[0] * hd[0] + hd[1] * hd[1] + hd[2] * hd[2];
  const float hurt_len = ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2];
  const float hurt_dot = ax[0] * off[0] + ax[1] * off[1] + ax[2] * off[2];
  const float seg_dot = hd[0] * ax[0] + hd[1] * ax[1] + hd[2] * ax[2];
  const float hit_dot = hd[0] * off[0] + hd[1] * off[1] + hd[2] * off[2];
  const float denom = hit_len * hurt_len - seg_dot * seg_dot;
  float s = 0, u = 0;   // along the hit, along the hurt
  if (near_zero(hurt_len)) {
    if (near_zero(hit_len)) { s = u = 0; }
    else { u = 0; s = std::clamp(-hit_dot / hit_len, 0.0f, 1.0f); }
  } else if (near_zero(denom)) {
    // Parallel: from whichever end of the hit is nearer the hurt's middle.
    const float mid[3] = {0.5f * ax[0] + u0[0], 0.5f * ax[1] + u0[1], 0.5f * ax[2] + u0[2]};
    const float d0 = (h0[0] - mid[0]) * (h0[0] - mid[0]) + (h0[1] - mid[1]) * (h0[1] - mid[1]) + (h0[2] - mid[2]) * (h0[2] - mid[2]);
    const float d1 = (h1[0] - mid[0]) * (h1[0] - mid[0]) + (h1[1] - mid[1]) * (h1[1] - mid[1]) + (h1[2] - mid[2]) * (h1[2] - mid[2]);
    s = d0 < d1 ? 0.0f : 1.0f;
    segment_distance(u0, u1, s == 0.0f ? h0 : h1, &u);
  } else {
    s = (seg_dot * hurt_dot - hurt_len * hit_dot) / denom;
    u = (hit_len * hurt_dot - seg_dot * hit_dot) / denom;
    if (s > 1 || s < 0 || u > 1 || u < 0) {
      float cu = 0, cs = 0;
      float hs, hdist, us, udist;
      if (s < 0) { hs = 0; hdist = segment_distance(u0, u1, h0, &cu); }
      else { hs = 1; hdist = segment_distance(u0, u1, h1, &cu); }
      if (u < 0) { us = 0; udist = segment_distance(h0, h1, u0, &cs); }
      else { us = 1; udist = segment_distance(h0, h1, u1, &cs); }
      if (hdist < udist) { s = hs; u = cu; }
      else { s = cs; u = us; }
    }
  }
  const float hc[3] = {hd[0] * s + h0[0], hd[1] * s + h0[1], hd[2] * s + h0[2]};
  const float uc[3] = {ax[0] * u + u0[0], ax[1] * u + u0[1], ax[2] * u + u0[2]};
  const float sep[3] = {hc[0] - uc[0], hc[1] - uc[1], hc[2] - uc[2]};
  const float dist = std::sqrt(sep[0] * sep[0] + sep[1] * sep[1] + sep[2] * sep[2]);
  if (near_zero(dist)) {
    *gap = dist - (hr + ur);
    std::memcpy(contact, hc, sizeof hc);
    return;
  }
  // The hurt radius measured in the bone's space (bones can be scaled).
  const Mtx34 inv = bone.inverse();
  float lh[3], lu[3];
  inv.apply(hc, lh);
  inv.apply(uc, lu);
  const float local = std::sqrt((lh[0] - lu[0]) * (lh[0] - lu[0]) + (lh[1] - lu[1]) * (lh[1] - lu[1]) + (lh[2] - lu[2]) * (lh[2] - lu[2]));
  const float scaled = local > 1e-9f ? ur * dist / local : ur;
  const float k = scaled / dist;
  for (int i = 0; i < 3; ++i) contact[i] = k * (hc[i] - uc[i]) + uc[i];
  *gap = dist - (hr + scaled);
}

// HitElement -> whether it can make an effect at all (catch, inert, disable, sleep... do not).
bool damaging(int element) { return element != 6 && element != 7 && element != 8 && element != 11 && element != 12 && element != 14 && element != 15; }

// Nothing left of how it was last drawn (a lean, a turn, a squash, its depth).
void upright(FighterModel& m) {
  m.set_turn(0.0f);
  m.set_lean(0.0f);
  m.set_feet(0);
  m.set_squash(1.0f, 1.0f);
  m.set_height_scale(-1.0f);
  m.set_depth(0.0f);
}

}  // namespace

// Attacks that met (ftColl_8007699C: two fighters', ftColl_80077970: a fighter's and an item): a fighter goes into
// hitlag though nobody was hurt or struck on a shield. The spark is halfway between the two hitboxes, one for each fighter
// whose attack was stopped.
static void find_clanks(const replay::Frames& fr, const FighterLookup& fighter, int32_t frame, std::vector<HitEvent>& out) {
  auto shield = [](const replay::FighterFrame& f) { return (f.action >= 0xB2 && f.action <= 0xB6) || (f.character == 14 && f.action >= 341 && f.action <= 345); };
  auto stopped = [&](int p, int fol) -> bool {
    const replay::FighterFrame *n = fr.at(p, fol, frame), *b = fr.at(p, fol, frame - 1);
    return n && b && n->character == b->character && b->action > 0x0B && n->action > 0x0B && n->hitlag >= 1.0f && n->hitlag > b->hitlag;
  };
  bool any = false;
  for (int p = 0; p < 4; ++p)
    for (int fol = 0; fol < 2; ++fol) {
      const replay::FighterFrame *n = fr.at(p, fol, frame), *b = fr.at(p, fol, frame - 1);
      if (!n || !b) continue;
      if (n->percent > b->percent + 0.001f) return;
      if (!stopped(p, fol)) continue;
      if (shield(*n)) return;
      any = true;
    }
  if (!any) return;
  struct Box { float at[3], radius; };
  auto boxes = [&](int p, int fol, Box put[4]) -> int {   // as it stood a frame on from the frame before
    const replay::FighterFrame *n = fr.at(p, fol, frame), *b = fr.at(p, fol, frame - 1);
    FighterModel* m = n && b ? fighter(p, fol, b->character) : nullptr;
    const uint32_t script = m ? script_of(*m, b->action) : 0;
    if (!script) return 0;
    Hitbox hb[4];
    run_script(m->data(), script, b->action_frame + 1.0f, hb);
    int count = 0;
    for (const Hitbox& h : hb) {
      if (!h.on || !damaging(h.element)) continue;
      if (!count) { upright(*m); m->pose_action(b->action, b->action_frame + 1.0f); m->place(n->x, n->y, b->facing); }
      const auto& joints = m->model().joints();
      int bone = h.common ? m->common_bone(h.bone) : m->bone_joint(h.bone);
      if (bone < 0 || (size_t)bone >= joints.size()) bone = 0;
      const float scale = m->scale();
      float o[3] = {h.offset[0], h.offset[1], h.offset[2]};
      if (h.ignore_scale && scale > 1e-6f) for (float& v : o) v /= scale;
      joints[(size_t)bone].world.apply(o, put[count].at);
      put[count++].radius = h.ignore_scale ? h.size : h.size * scale;
    }
    return count;
  };
  for (int p = 0; p < 4; ++p)
    for (int fol = 0; fol < 2; ++fol) {
      if (!stopped(p, fol)) continue;
      Box own[4], other[4];
      const int n = boxes(p, fol, own);
      if (!n) continue;
      float best = 12.0f;
      HitEvent ev;
      ev.frame = frame; ev.port = p; ev.follower = fol; ev.clank = true;
      auto near_to = [&](const Box& x) {
        for (int i = 0; i < n; ++i) {
          const float dx = own[i].at[0] - x.at[0], dy = own[i].at[1] - x.at[1];
          const float gap = std::sqrt(dx * dx + dy * dy) - own[i].radius - x.radius;
          if (gap >= best) continue;
          best = gap;
          for (int k = 0; k < 3; ++k) ev.pos[k] = 0.5f * (own[i].at[k] + x.at[k]);
        }
      };
      for (int q = 0; q < 4; ++q)
        for (int qf = 0; qf < 2 && q != p; ++qf)
          for (int i = 0, c = boxes(q, qf, other); i < c; ++i) near_to(other[i]);
      const float to_fighter = best;
      if ((size_t)(frame - 1 - fr.first) < fr.items.size())
        for (const replay::ItemFrame& it : fr.items[(size_t)(frame - 1 - fr.first)])   // (not what a fighter holds: a blaster, a bow, a cape)
          if (it.kind >= 0x30 && it.owner >= 0 && it.owner != p && !(it.kind >= 0x4A && it.kind <= 0x4D) && it.kind != 0x53 && it.kind != 0x54)
            if (near_to({{it.x + it.vx, it.y + it.vy, 0.0f}, 2.0f}); best < to_fighter && ev.item != it.kind) ev.item = it.kind;
      if (best < 12.0f) out.push_back(ev);
    }
}

std::vector<HitEvent> find_hits(const replay::Frames& fr, const FighterLookup& fighter) {
  std::vector<HitEvent> out;
  find_hits(fr, fighter, fr.first, fr.last, out);
  return out;
}

void find_hits(const replay::Frames& fr, const FighterLookup& fighter, int32_t from_frame, int32_t to_frame, std::vector<HitEvent>& out) {
  if (!fr.ok) return;
  for (int32_t frame = std::max(from_frame, fr.first + 1); frame <= std::min(to_frame, fr.last); ++frame) {
    for (int port = 0; port < 4; ++port) {
      for (int follower = 0; follower < 2; ++follower) {
        const replay::FighterFrame* now = fr.at(port, follower, frame);
        const replay::FighterFrame* before = fr.at(port, follower, frame - 1);
        if (!now || !before || now->stocks != before->stocks || now->character != before->character) continue;
        const float damage = now->percent - before->percent;
        if (!(damage > 0.001f) || now->action <= 0x0B) continue;
        // Off the screen, in the magnifying glass: 1% now and then, no hit (a hit holds its victim still).
        if (damage < 1.01f && now->hitlag == 0 && !(now->action >= 0x4B && now->action <= 0x5B && now->action != before->action)) continue;
        FighterModel* victim = fighter(port, follower, now->character);
        if (!victim) continue;
        HitEvent ev;
        ev.frame = frame;
        ev.port = port;
        ev.follower = follower;
        ev.attacker = now->last_hit_by < 4 ? now->last_hit_by : -1;
        ev.damage = damage;
        // The misc value is hitstun only in the damage states (DamageHi1 0x4B .. DamageFlyRoll 0x5B).
        const bool damaged = now->action >= 0x4B && now->action <= 0x5B;
        ev.knockback = damaged && now->hitstun > 0 ? (now->hitstun + 0.5f) / 0.4f : 0.0f;
        ev.facing = before->facing;
        ev.spark_variant = spark_variant(*victim);
        // ---- the victim's hurtboxes as they stood when the hit landed: its pose of the frame
        // before, a frame on (this frame's post-frame state is already the damage's).
        const std::vector<Hurtbox> hurts = hurtboxes(*victim);
        if (hurts.empty()) continue;
        upright(*victim);
        victim->pose_action(before->action, before->action_frame + 1.0f);
        victim->place(now->x, now->y, before->facing);
        struct HurtNow { float a[3], b[3], radius; Mtx34 bone; };
        std::vector<HurtNow> hn;
        const auto& vj = victim->model().joints();
        for (const Hurtbox& h : hurts) {
          if (h.bone < 0 || (size_t)h.bone >= vj.size()) continue;
          HurtNow x;
          x.bone = vj[(size_t)h.bone].world;
          x.bone.apply(h.a, x.a);
          x.bone.apply(h.b, x.b);
          x.radius = h.radius;
          hn.push_back(x);
        }
        if (hn.empty()) continue;
        auto nearest = [&](const float h0[3], const float h1[3], float radius, float contact[3]) {
          float best = 1e30f;
          for (const HurtNow& x : hn) {
            float c[3], gap = 0;
            capsule_contact(h0, h1, x.a, x.b, x.bone, radius, x.radius, c, &gap);
            if (gap < best) { best = gap; std::memcpy(contact, c, 12); }
          }
          return best;
        };
        bool found = false;
        float far_gap = 1e30f;   // the nearest hitbox out that did not reach: what it was hit with, when nothing else says
        Hitbox far_box;
        // ---- the attacker's hitboxes: the leader's, then Nana's; as the attacker stands this
        // frame, or (when it was hit back in the same frame: a trade) as it stood a frame on from
        // the frame before. Unknown attacker (a pummel or a throw records none): every other port.
        const auto held = [](int a) { return a >= 0xEF && a <= 0xF3; };
        // (A special's grab or throw, ShoulderedWait to ThrownKirby: carried, swallowed, clawed; not an egg's.)
        const auto taken = [](int a) { return a >= 0x10A && a <= 0x125 && !(a >= 0x113 && a <= 0x115); };
        const bool released = (held(before->action) && !held(now->action)) || taken(before->action);   // out of a throw: only its thrower's own hitboxes
        auto try_attack = [&](int aport, int afol, const replay::FighterFrame& an, const replay::FighterFrame* ab) {
          if (aport == port && afol == follower) return false;
          FighterModel* attacker = fighter(aport, afol, an.character);
          if (!attacker) return false;
          const uint32_t script = script_of(*attacker, an.action);
          if (!script || (released && (an.action < 0xDB || an.action > 0xDE))) return false;
          Hitbox hb[4];
          run_script(attacker->data(), script, an.action_frame, hb, released);
          bool any = false;
          for (const Hitbox& h : hb) any |= h.on && damaging(h.element);
          if (!any) return false;
          // Where each was a frame before, when it was out then too (the same action, not remade since).
          Hitbox prev[4];
          const bool same = ab && ab->action == an.action && ab->character == an.character && ab->action_frame <= an.action_frame;
          if (same) run_script(attacker->data(), script, ab->action_frame, prev, released);
          float pos_now[4][3], pos_before[4][3];
          const float scale = attacker->scale();
          auto place_boxes = [&](const replay::FighterFrame& f, const Hitbox* boxes, float out_pos[4][3]) {
            upright(*attacker);
            attacker->pose_action(f.action, f.action_frame);
            attacker->place(f.x, f.y, f.facing);
            const auto& joints = attacker->model().joints();
            for (int i = 0; i < 4; ++i) {
              if (!boxes[i].on) continue;
              int bone = boxes[i].bone;
              bone = boxes[i].common ? attacker->common_bone(bone) : attacker->bone_joint(bone);
              if (bone < 0 || (size_t)bone >= joints.size()) bone = 0;
              float o[3] = {boxes[i].offset[0], boxes[i].offset[1], boxes[i].offset[2]};
              if (boxes[i].ignore_scale && scale > 1e-6f) for (float& v : o) v /= scale;
              joints[(size_t)bone].world.apply(o, out_pos[i]);
            }
          };
          if (same) place_boxes(*ab, prev, pos_before);
          place_boxes(an, hb, pos_now);
          // The first hitbox (by id) to touch a hurtbox; failing that, the one that comes closest.
          float best_gap = 1e30f, best_pos[3] = {0, 0, 0};
          int best = -1;
          for (int i = 0; i < 4; ++i) {
            const Hitbox& h = hb[i];
            if (!h.on || !damaging(h.element)) continue;
            if (released && h.since < an.action_frame - 1.01f) continue;   // (it struck before, while it was held)
            const bool swept = same && prev[i].on && prev[i].group == h.group && h.since <= ab->action_frame;
            const float* h0 = swept ? pos_before[i] : pos_now[i];
            const float radius = h.ignore_scale ? h.size : h.size * scale;
            float contact[3];
            const float gap = nearest(h0, pos_now[i], radius, contact);
            if (gap <= 0) { best = i; best_gap = gap; std::memcpy(best_pos, contact, 12); break; }
            if (gap < best_gap) { best = i; best_gap = gap; std::memcpy(best_pos, contact, 12); }
          }
          // A miss by more than a body's width is not this attack's hit (a projectile's, a throw's).
          if (best >= 0 && best_gap > 8.0f && best_gap < far_gap) { far_gap = best_gap; far_box = hb[best]; }
          if (best < 0 || best_gap > 8.0f) return false;
          ev.exact = best_gap <= 0;
          ev.released = released;
          ev.element = hb[best].element;
          ev.severity = hb[best].severity;
          ev.sound = hb[best].sound;
          ev.angle = (float)hb[best].angle;
          if (ev.attacker < 0) ev.attacker = aport;
          std::memcpy(ev.pos, best_pos, 12);
          return true;
        };
        for (int aport = 0; aport < 4 && !found; ++aport) {
          if (ev.attacker >= 0 ? aport != ev.attacker : aport == port) continue;
          for (int afol = 0; afol < 2 && !found; ++afol) {
            const replay::FighterFrame* an = fr.at(aport, afol, frame);
            const replay::FighterFrame* ab = fr.at(aport, afol, frame - 1);
            if (an && try_attack(aport, afol, *an, ab)) { found = true; break; }
            // (A hitbox out for one frame, gone again by this one's.)
            if (an && ab && an->action == ab->action && ab->action_frame != an->action_frame && try_attack(aport, afol, *ab, nullptr)) { found = true; break; }
            if (ab && (!an || an->action != ab->action)) {
              replay::FighterFrame on = *ab;
              on.action_frame += 1.0f;
              if (an) { on.x = an->x; on.y = an->y; }
              if (try_attack(aport, afol, on, ab)) found = true;
            }
          }
        }
        // ---- a projectile of the attacker's near the victim; one that went with the hit, touching, rather than an
        // attack that only came close (the Ice Climbers' ice, struck by the hammer still swinging)
        const bool close = found && !ev.exact && !released;
        if ((!found || close) && (size_t)(frame - fr.first) < fr.items.size()) {
          float best_gap = 1e30f, best_pos[3];
          const replay::ItemFrame* by = nullptr;
          const auto& items = fr.items[(size_t)(frame - fr.first)];
          // (Not what a fighter holds or wears: a blaster, a bow, a cape, a bat, a yo-yo's string.)
          auto strikes = [&](const replay::ItemFrame& it) {
            return !(it.owner >= 0 && ev.attacker >= 0 && it.owner != ev.attacker) && !(it.kind >= 0x4A && it.kind <= 0x4D) &&
                   (ev.attacker >= 0 || it.kind < 0x30 || (it.owner >= 0 && it.owner != port));
          };
          for (const replay::ItemFrame& it : items) {
            if (close || !strikes(it)) continue;
            const float p[3] = {it.x, it.y, 0};
            float contact[3];
            float gap = nearest(p, p, 2.0f, contact);
            // A common item (a Bob-omb, a crate) that has just gone off reaches much further than its body.
            bool off = false;
            if (it.kind < 0x30 && frame - 8 > fr.first)
              for (const replay::ItemFrame& o : fr.items[(size_t)(frame - 8 - fr.first)]) off |= o.spawn == it.spawn && o.state != it.state;
            if (off && gap > 0.0f && gap < 30.0f) gap = 0.0f;
            if (gap < best_gap) { best_gap = gap; std::memcpy(best_pos, contact, 12); by = &it; }
          }
          // One that went with the hit (an arrow): along its last step.
          if (frame > fr.first)
            for (const replay::ItemFrame& it : fr.items[(size_t)(frame - 1 - fr.first)]) {
              if (!strikes(it) || std::any_of(items.begin(), items.end(), [&](const replay::ItemFrame& o) { return o.spawn == it.spawn; })) continue;
              const float p0[3] = {it.x, it.y, 0}, p1[3] = {it.x + it.vx, it.y + it.vy, 0};
              float contact[3];
              const float gap = nearest(p0, p1, 2.0f, contact);
              if (gap < best_gap) { best_gap = gap; std::memcpy(best_pos, contact, 12); by = &it; }
            }
          const bool struck = best_gap < (close ? 1e-3f : 12.0f);
          found = found || struck;
          if (struck) { std::memcpy(ev.pos, best_pos, 12); ev.element = 0; ev.severity = 1; ev.item = by->kind; ev.item_state = by->state; }
          // (Its state before the hit: what it did then is what struck.)
          if (struck && frame > fr.first)
            for (const replay::ItemFrame& it : fr.items[(size_t)(frame - 1 - fr.first)])
              if (it.spawn == by->spawn) ev.item_state = it.state;
        }
        // ---- a Blizzard (SpecialLw, SpecialAirLw, either climber's): a puff can strike in the frame it is made, no
        // item ever seen. (A held fighter's hits name no attacker: any climber's near it.)
        for (int aport = 0; aport < 4 && !found && !released; ++aport) {
          if (ev.attacker >= 0 ? aport != ev.attacker : aport == port) continue;
          for (int afol = 0; afol < 2 && !found; ++afol) {
            const replay::FighterFrame* an = fr.at(aport, afol, frame);
            if (!an || (an->character != 10 && an->character != 11) || (an->action != 357 && an->action != 358)) continue;
            const float from[3] = {an->x, an->y + 5.0f, 0};
            float contact[3];
            if (nearest(from, from, 0.0f, contact) > 30.0f) continue;
            std::memcpy(ev.pos, contact, 12);
            ev.element = 0;
            ev.severity = 1;
            ev.item = 0x6B;
            ev.item_state = 0;
            found = true;
          }
        }
        // ---- otherwise: the victim's hurtbox nearest the attacker
        // (A laser fired in a throw, Fox's and Falco's ThrowF to ThrowLw, can strike in the frame it is made: no item is ever seen.)
        if (!found && ev.attacker >= 0 && !held(before->action))
          if (const replay::FighterFrame* an = fr.at(ev.attacker, 0, frame); an && (an->character == 1 || an->character == 22) && an->action >= 0xDB && an->action <= 0xDE) {
            ev.item = an->character == 1 ? 0x36 : 0x37;
            ev.item_state = 1;
          }
        if (!found) {
          float from[3] = {now->x, now->y + 8.0f, 0};
          if (ev.attacker >= 0) {
            if (const replay::FighterFrame* an = fr.at(ev.attacker, 0, frame)) { from[0] = an->x; from[1] = an->y + 8.0f; }
          }
          float contact[3];
          nearest(from, from, 0.0f, contact);
          std::memcpy(ev.pos, contact, 12);
          ev.element = far_box.on ? far_box.element : 0;
          // Let go of by a throw (or a Falcon Dive): the damage the throw itself deals.
          if ((held(before->action) && !held(now->action)) || (before->action >= 0x113 && before->action <= 0x115 && now->action != before->action))
            for (int aport = 0; aport < 4; ++aport) {
              const replay::FighterFrame* ab = ev.attacker < 0 || ev.attacker == aport ? fr.at(aport, 0, frame - 1) : nullptr;
              FighterModel* by = ab && aport != port ? fighter(aport, 0, ab->character) : nullptr;
              if (!by) continue;
              Hitbox none[4];
              int element = -1;
              const replay::FighterFrame* an = fr.at(aport, 0, frame);
              run_script(by->data(), script_of(*by, ab->action), 4096.0f, none, true, &element);
              if (element < 0 && an && an->character == ab->character) run_script(by->data(), script_of(*by, an->action), 4096.0f, none, true, &element);
              if (element >= 0) { ev.element = element; break; }
            }
          ev.severity = far_box.on ? far_box.severity : 1;
          // (A throw's own damage has no hit sound: its script plays one.)
          ev.sound = held(before->action) && !held(now->action) && ev.item < 0 ? -1 : far_box.on ? far_box.sound : 1;
        }
        out.push_back(ev);
      }
    }
    find_clanks(fr, fighter, frame, out);
  }
}

}  // namespace launcher
