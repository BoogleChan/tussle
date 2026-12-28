// The fighters' own items in the replay preview's EffectWorld (see effects.h): every article a
// fighter's file registers (it_8026B3F8 in each fighter's OnLoad: ftData +0x48's list, an item kind
// per article), drawn wherever the replay has an item of that kind, the way the game draws an item
// (itdraw.c it_8026EECC):
//   - its model (the article's +0x10), at the article's size (its attributes +0x60, Item_8026849C);
//   - its state's animation (it_803F3100's state tables: the animation each state plays,
//     Item_80268E5C) from the frame the state began, its joints and materials;
//   - turned the way it faces when its attributes say so (+1 bit 0x20, Item_80268E5C's
//     HSD_JObjSetFacingDirItem), and spun as it flies (+0xC, it_80274658 / it_80274A64: about the
//     axis its attributes' +1 top bits name, on the joint its model's +0xC bits name);
//   - or held: pinned to the bone of its holder it is attached to (Item_8026AB54 -> it_80274F48:
//     the article's held joint takes the bone's place and turn), in the states it is held in.
// Fox's and Falco's lasers, blasters and Illusions, and Peach's turnip, parasol and Toad keep their
// own code (effects_fighters.cpp draw_items); the rest come here.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstring>

#include "effects.h"

namespace launcher {

namespace {
constexpr float kHalfPi = 1.57079632679490f;
constexpr uint32_t JOBJ_HIDDEN = 1u << 4;

float f32a(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }

// The articles each fighter registers (internal kind -> article index -> item kind). A kind of -1
// is read from the fighter's attributes (ftData +4) at `attr`, as its OnLoad reads it.
struct Reg { int fighter, article, kind, attr; };
constexpr Reg kRegs[] = {
    {0x01, 0, -1, 0x1C}, {0x01, 2, 0x38, -1}, {0x16, 0, -1, 0x1C}, {0x16, 3, 0x39, -1},      // Fox, Falco: the laser, the Illusion
    {0x00, 0, 0x30, -1}, {0x00, 2, 0x53, 0x14},                                            // Mario: fireball, cape
    {0x15, 1, 0x31, -1}, {0x15, 3, 0x54, 0x14},                                            // Dr. Mario: pill, sheet
    {0x11, 0, 0x69, -1},                                                                   // Luigi: fireball
    {0x06, 0, -1, 0x48}, {0x06, 1, -1, 0x2C}, {0x06, 2, -1, 0xBC}, {0x06, 3, -1, 0x0C}, {0x06, 4, -1, 0x10},   // Link
    {0x14, 0, -1, 0x48}, {0x14, 1, -1, 0x2C}, {0x14, 2, -1, 0xBC}, {0x14, 3, -1, 0x0C}, {0x14, 4, -1, 0x10},   // Young Link
    {0x14, 5, 0x7B, -1},                                                                   // his milk
    {0x08, 0, 0x42, -1}, {0x08, 1, 0x43, -1}, {0x08, 2, 0x44, -1}, {0x08, 8, 0x4E, -1},    // Ness: PK Fire, its pillar, PK Flash
    {0x08, 3, 0x45, -1}, {0x08, 4, 0x46, -1}, {0x08, 5, 0x47, -1}, {0x08, 6, 0x48, -1},    // PK Thunder and its tail
    {0x08, 7, 0x49, -1}, {0x08, 9, 0x65, -1}, {0x08, 10, 0x66, -1},                        // the bat, the yo-yo
    {0x09, 0, 0x62, -1}, {0x09, 1, 0x63, -1}, {0x09, 2, 0x67, -1}, {0x09, 3, 0x68, -1}, {0x09, 4, 0x6F, -1},   // Peach: the bomber's blast, a vegetable, the parasol, Toad, his spores
    {0x0C, 0, -1, 0xDC}, {0x0C, 1, -1, 0x14}, {0x0C, 2, -1, 0x18},                         // Pikachu
    {0x17, 0, -1, 0xDC}, {0x17, 1, -1, 0x14}, {0x17, 2, -1, 0x18},                         // Pichu
    {0x0A, 0, 0x6A, -1}, {0x0A, 1, 0x6B, -1}, {0x0A, 2, 0x71, -1},                         // Popo
    {0x0B, 0, 0x6A, -1}, {0x0B, 1, 0x6B, -1}, {0x0B, 2, 0x71, -1},                         // Nana
    {0x0D, 0, 0x5D, -1}, {0x0D, 1, 0x5E, -1}, {0x0D, 2, 0x5F, -1}, {0x0D, 3, 0x60, -1},    // Samus
    {0x07, 0, 0x4F, -1}, {0x07, 1, 0x50, -1}, {0x07, 2, 0x55, -1}, {0x07, 3, 0x61, -1},    // Sheik
    {0x0E, 0, 0x56, -1}, {0x0E, 1, 0x58, -1}, {0x0E, 2, 0x57, -1},                         // Yoshi
    {0x13, 0, 0x6C, -1}, {0x13, 1, 0x6D, -1},                                              // Zelda
    {0x10, 0, 0x6E, -1}, {0x10, 1, 0x70, -1},                                              // Mewtwo
    {0x05, 0, 0x64, -1},                                                                   // Bowser
    {0x18, 0, 0x72, -1}, {0x18, 1, 0x73, -1}, {0x18, 2, 0x74, -1}, {0x18, 3, 0x75, -1}, {0x18, 4, 0x76, -1},   // Mr. Game & Watch
    {0x18, 5, 0x77, -1}, {0x18, 6, 0x78, -1}, {0x18, 7, 0x79, -1}, {0x18, 8, 0x7A, -1}, {0x18, 9, 0x7C, -1},
    {0x04, 0, 0x32, -1}, {0x04, 1, 0x33, -1}, {0x04, 2, 0x34, -1}, {0x04, 3, 0x35, -1},    // Kirby
};

// What each state of the fighters' item kinds 0x30..0x81 plays (it_803F3100's state tables: the
// index into the article's state list, -1 none), from the decomp.
constexpr int kFirstKind = 0x30, kLastKind = 0x81, kMaxStates = 18;
struct StateAnims { int8_t n; int8_t anim[kMaxStates]; };
constexpr StateAnims kStateAnims[kLastKind - kFirstKind + 1] = {
    {1, {0}},                                   // 30 Mario's fireball
    {7, {0, 1, 2, 1, 3, 4, 5}},                 // 31 Dr. Mario's pill
    {1, {0}}, {1, {0}}, {1, {0}}, {1, {0}},     // 32..35 Kirby's
    {2, {0, 1}}, {2, {0, 1}},                   // 36, 37 lasers
    {3, {0, 1, 2}}, {3, {0, 1, 2}},             // 38, 39 Illusions
    {7, {0, 0, 1, 1, 0, 2, 0}}, {7, {0, 0, 1, 1, 0, 2, 0}},            // 3A, 3B bombs
    {4, {-1, 0, 1, 2}}, {4, {-1, 0, 1, 2}},                            // 3C, 3D boomerangs
    {9, {-1, -1, -1, -1, -1, -1, -1, -1, -1}}, {9, {-1, -1, -1, -1, -1, -1, -1, -1, -1}},   // 3E, 3F hookshots
    {5, {-1, 0, -1, -1, -1}}, {5, {-1, 0, -1, -1, -1}},                // 40, 41 arrows
    {1, {0}}, {1, {0}}, {3, {0, 1, 2}},                                // 42 PK Fire, 43 its pillar, 44 PK Flash
    {1, {0}}, {1, {0}}, {1, {0}}, {1, {0}}, {1, {0}},                  // 45 PK Thunder, 46..49 its tail
    {11, {0, 1, 2, 3, 4, 5, 6, 7, 8, -1, -1}}, {11, {0, 1, 2, 3, 4, 5, 6, 7, 8, -1, -1}},   // 4A, 4B blasters
    {7, {0, 1, 2, 3, 4, 5, -1}}, {7, {0, 1, 2, 3, 4, 5, -1}},         // 4C, 4D bows
    {1, {0}},                                                          // 4E PK Flash's blast
    {5, {0, 1, 2, 3, 4}}, {1, {-1}},                                   // 4F, 50 Sheik's needles
    {3, {-1, 0, 0}}, {3, {-1, 0, 0}},                                  // 51, 52 Thunder
    {2, {0, 1}}, {2, {0, 1}},                                          // 53, 54 capes
    {1, {0}},                                                          // 55 Sheik's vanish
    {3, {-1, 0, 1}}, {3, {-1, -1, -1}}, {1, {0}},                      // 56 Yoshi's egg, 57 egg lay, 58 star
    {2, {0, 1}}, {1, {0}}, {2, {0, 1}}, {1, {0}},                      // 59..5C Thunder Jolts
    {4, {0, 0, 0, 1}}, {9, {0, 1, 2, 3, 4, 5, 6, 7, 8}}, {4, {0, 1, 2, 3}},   // 5D Samus's bomb, 5E charge shot, 5F missile
    {9, {-1, -1, -1, -1, -1, -1, -1, -1, -1}}, {5, {-1, -1, -1, -1, -1}},     // 60 grapple beam, 61 Sheik's chain
    {2, {0, 1}}, {5, {1, -1, 2, 2, -1}}, {1, {0}},                     // 62 Peach's blast, 63 turnip, 64 Bowser's flame
    {2, {0, -1}}, {4, {-1, -1, -1, -1}},                               // 65 Ness's bat, 66 yo-yo
    {3, {-1, 0, 1}}, {2, {0, 1}}, {1, {0}},                            // 67 parasol, 68 Toad, 69 Luigi's fireball
    {4, {-1, -1, 0, 0}}, {1, {0}},                                     // 6A Ice Shot, 6B Blizzard
    {2, {0, 1}}, {1, {0}}, {1, {0}}, {1, {0}},                         // 6C Din's Fire, 6D its blast, 6E Disable, 6F spores
    {18, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 1, 2, 3, 4, 5, 6, 7, 8}},      // 70 Shadow Ball
    {4, {-1, -1, -1, -1}},                                             // 71 the Ice Climbers' string
    {4, {0, 1, 2, 3}}, {1, {0}}, {1, {0}}, {2, {0, 1}}, {2, {0, 1}},   // 72..76 Mr. Game & Watch's
    {2, {0, 1}}, {1, {0}}, {2, {0, 1}}, {2, {0, 1}},                   // 77..7A
    {2, {0, 1}},                                                       // 7B Young Link's milk
    {2, {0, 0}},                                                       // 7C Mr. Game & Watch's rescue
    {1, {0}}, {2, {0, 1}}, {1, {0}}, {2, {0, 1}}, {2, {0, 1}},         // 7D..81 the hands'
};

// The states an item is held in, and what holds it: the holder's bone (as the game numbers it:
// Item_8026AB54's part, it_80274F48 -> ftLib_GetPartJObj), or a common part (Fighter_Part, when the
// fighter's code passes ftParts_GetBoneIndex(fp, part)). From the state logs (Item xDC8 bit x13 and
// xDC4) and, for those no log has, the decomp's calls.
struct Hold { int kind; uint32_t states; int bone, part; };
constexpr uint32_t kAll = 0xFFFFFFFFu;
constexpr Hold kHolds[] = {
    {0x33, 1u << 0, -1, 49},                        // Kirby's hammer (RThumbNb)
    {0x3A, 1u << 0, -1, 49}, {0x3B, 1u << 0, -1, 49},   // bombs pulled out
    {0x3C, 1u << 0, -1, 31}, {0x3D, 1u << 0, -1, 31},   // boomerangs before the throw (LThumbNb)
    {0x3E, kAll, -1, 49}, {0x3F, kAll, -1, 49},         // hookshots
    {0x40, 1u << 0, -1, 31}, {0x41, 1u << 0, -1, 31},   // arrows nocked
    {0x4C, kAll, -1, 49}, {0x4D, kAll, -1, 49},         // bows
    {0x50, kAll, -1, 22},                           // Sheik's needles in her hand (L1stNa)
    {0x53, kAll, -1, 49}, {0x54, kAll, -1, 49},         // capes
    {0x56, 1u << 0, 31, -1},                        // Yoshi's egg before the throw
    {0x5E, 1u << 0, 50, -1},                        // the charge shot charging (RHandNb)
    {0x60, kAll, 51, -1},                           // the grapple beam (ThrowN)
    {0x61, kAll, 26, -1},                           // Sheik's chain (L3rdNa)
    {0x65, kAll, 42, -1}, {0x66, kAll, 42, -1},         // Ness's bat and yo-yo (R2ndNa)
    {0x70, 1u << 0, -1, 22},                        // the Shadow Ball charging
    {0x71, kAll, 29, -1},                           // the Ice Climbers' string (L4thNb)
    {0x72, kAll, 32, -1}, {0x73, kAll, 32, -1}, {0x74, kAll, 32, -1},   // Mr. Game & Watch's (LHandNb...)
    {0x75, kAll, 1, -1}, {0x76, kAll, 17, -1}, {0x77, kAll, 21, -1},
    {0x78, kAll, 32, -1}, {0x79, kAll, 0, -1}, {0x7C, 1u << 0, 0, -1},
    {0x7B, kAll, -1, 31},                           // Young Link's milk
};
// Popo and Nana share their articles.
bool same_fighter(int a, int b) { return a == b || ((a == 0x0A || a == 0x0B) && (b == 0x0A || b == 0x0B)); }

const Hold* hold_of(int kind, int state) {
  for (const Hold& h : kHolds)
    if (h.kind == kind) return state >= 0 && state < 32 && ((h.states >> state) & 1) ? &h : nullptr;
  return nullptr;
}

// The states whose whole model the game hides (HSD_JObjSetFlagsAll / it_8026BB44 from the item's
// code: a bomb going off, Sheik's vanish, Samus's bomb going off and her missile's end, Yoshi's
// egg breaking), seen in the state logs; kAll for every state.
struct Hidden { int kind; uint32_t states; };
constexpr Hidden kHidden[] = {
    {0x3A, 1u << 5}, {0x3B, 1u << 5}, {0x55, kAll}, {0x56, 1u << 2}, {0x5D, 1u << 3}, {0x5F, (1u << 2) | (1u << 3)},
};
bool hidden_state(int kind, int state) {
  for (const Hidden& h : kHidden)
    if (h.kind == kind) return state >= 0 && state < 32 && ((h.states >> state) & 1);
  return false;
}
bool is_arrow(int kind) { return kind == 0x40 || kind == 0x41; }

int child_joint(const HsdModel& m, int j) {
  if (j < 0) return -1;
  const auto& js = m.joints();
  for (size_t i = (size_t)j + 1; i < js.size(); ++i) if (js[i].parent == j) return (int)i;
  return -1;
}

// A held joint pinned to a hand: the hand's place and turn, the joint's own size kept.
Mtx34 pinned_to(const Mtx34& own, const Mtx34& hw) {
  Mtx34 pin;
  for (int k = 0; k < 3; ++k) {
    float hm = 0, om = 0;
    for (int r = 0; r < 3; ++r) { hm += hw.m[r][k] * hw.m[r][k]; om += own.m[r][k] * own.m[r][k]; }
    hm = std::sqrt(hm); om = std::sqrt(om);
    const float k2 = hm > 1e-10f ? om / hm : 0.0f;
    for (int r = 0; r < 3; ++r) pin.m[r][k] = hw.m[r][k] * k2;
  }
  for (int r = 0; r < 3; ++r) pin.m[r][3] = hw.m[r][3];
  return pin;
}

// HSD_MtxGetRotation: the turn (X, then Y, then Z) in a matrix, whatever its scale.
void turn_of(const Mtx34& w, float out[3]) {
  float len[3];
  for (int c = 0; c < 3; ++c) len[c] = std::sqrt(w.m[0][c] * w.m[0][c] + w.m[1][c] * w.m[1][c] + w.m[2][c] * w.m[2][c]);
  out[0] = out[1] = out[2] = 0.0f;
  if (len[0] < 1e-10f || len[1] < 1e-10f || len[2] < 1e-10f) return;
  out[1] = std::asin(std::clamp(-w.m[2][0] / len[0], -1.0f, 1.0f));
  if (std::cos(out[1]) >= 1e-10f) {
    out[0] = std::atan2(w.m[2][1] / len[1], w.m[2][2] / len[2]);
    out[2] = std::atan2(w.m[1][0] / len[0], w.m[0][0] / len[0]);
  } else {
    out[0] = std::atan2(w.m[0][1] / len[1], w.m[1][1] / len[1]);
  }
}

}  // namespace

// The kinds the other code draws (effects_fighters.cpp): Fox's and Falco's, Peach's turnip,
// parasol and Toad.
bool EffectWorld::own_article_code(int kind) {
  return (kind >= 0x36 && kind <= 0x39) || kind == 0x4A || kind == 0x4B || kind == 0x63 || kind == 0x67 || kind == 0x68;
}

// `seen`: the item kinds the match has (or may have), so only those are loaded.
void EffectWorld::load_articles(Canvas& canvas, const std::vector<LiveFighter>& roster, const std::vector<bool>& seen) {
  articles_.clear();
  item_facts_.clear();
  article_keys_.clear();
  throws_.clear();
  spin_step_ = 15.0f;
  if (!lookup_) return;
  // itCommonData +0x68: the step it_80274658 sets the spin with (inlines.h's spawn path). The state
  // logs agree: Luigi's fireball and Dr. Mario's pill (spin 200) turn 30 degrees a frame.
  if (disc_.disc_file) {
    std::vector<uint8_t> co;
    Archive ar;
    uint32_t pub = 0, common = 0, w = 0;
    if (item_file(co) && ar.load(std::move(co)) && ar.root("itPublicData", &pub) && ar.pointer(pub, &common) &&
        ar.u32(common + 0x68, &w)) {
      const float v = f32a(w);
      if (v > 0.0f && v < 360.0f) spin_step_ = v;
    }
  }
  std::map<int, uint32_t> bases;   // a fighter file's place in the canvas's memory, by internal kind
  for (const LiveFighter& who : roster) {
    {
      const int ch = who.kind;
      FighterModel* fm = lookup_(who.port, who.follower, ch);
      if (!fm) continue;
      const Archive& d = fm->data();
      uint32_t ft = 0, list = 0, ext = 0;
      if (!d.root_at(0, &ft) || !d.pointer(ft + 0x48, &list)) continue;
      d.pointer(ft + 0x04, &ext);
      for (const Reg& r : kRegs) {
        if (r.fighter != ch) continue;
        int kind = r.kind;
        uint32_t w = 0;
        if (r.attr >= 0) kind = ext && d.u32(ext + (uint32_t)r.attr, &w) ? (int)w : -1;
        if (kind < kFirstKind || kind > kLastKind || !seen[(size_t)kind]) continue;
        uint32_t art = 0;
        if (!d.pointer(list + 4u * (uint32_t)r.article, &art)) continue;
        if (!item_facts_.count(kind)) {
          ItemFacts& f = item_facts_[kind];
          uint32_t attr = 0, states = 0;
          f.data = &d;
          d.pointer(art, &f.item);
          d.pointer(art + 4, &f.special);
          if (d.pointer(art, &attr)) for (uint32_t k = 0; k < 2; ++k) if (d.u32(attr + 0x64 + 4 * k, &w)) f.ends[k] = (int)w;
          if (d.pointer(art + 0x0C, &states))
            for (uint32_t s = 0; s < 8 && states + 0x10u * (s + 1) <= d.size(); ++s) { d.pointer(states + 0x10u * s, &f.anims[s]); d.pointer(states + 0x10u * s + 0xC, &f.scripts[s]); }
        }
        if (own_article_code(kind) || articles_.count(kind)) continue;
        uint32_t& base = bases[ch];
        if (!base) base = fm->data_base();
        add_article(canvas, d, base, art, kind, ch);
      }
    }
  }
  // The stage's own items (Ground_801C1E94's itemdata: pointers to {kind, article} until a null one): Yoshi's Story's
  // Shy Guys, Fourside's, Venom's lasers and the rest.
  auto wanted = [&](int kind) { return kind >= 0 && kind < (int)seen.size() && seen[(size_t)kind] && !articles_.count(kind); };
  uint32_t list = 0;
  if (stage_archive_ && stage_base_ && stage_archive_->root("itemdata", &list))
    for (uint32_t n = 0, row = 0, kind = 0, art = 0; n < 64 && stage_archive_->pointer(list + 4 * n, &row); ++n)
      if (stage_archive_->u32(row, &kind) && wanted((int)kind) && stage_archive_->pointer(row + 4, &art))
        add_article(canvas, *stage_archive_, stage_base_, art, (int)kind, -1);
  // Every other item: ItCo's lists (itPublicData +4 the common ones, +8 the five after them, +0xC the Poke Ball's).
  other_items_.reset();
  uint32_t other_base = 0, pub = 0;
  for (int kind = 0; kind < 0xD0; ++kind) {
    const bool own = kind < 0x30 || kind >= 0xA1;
    if (!own || !wanted(kind) || common_item_kind(kind)) continue;
    if (!other_items_) {
      std::vector<uint8_t> co;
      other_items_ = std::make_unique<Archive>();
      if (!item_file(co) || !other_items_->load(std::move(co)) || !other_items_->root("itPublicData", &pub)) { other_items_.reset(); break; }
    }
    uint32_t arts = 0, art = 0;
    const uint32_t at = kind < 0x2B ? 4 : kind < 0x30 ? 8 : 0xC, first = kind < 0x2B ? 0 : kind < 0x30 ? 0x2B : 0xA1;
    if (other_items_->pointer(pub + at, &arts) && other_items_->pointer(arts + 4u * ((uint32_t)kind - first), &art))
      add_article(canvas, *other_items_, other_base, art, kind, -1);
  }
}

bool EffectWorld::item_file(std::vector<uint8_t>& out) const {
  return disc_.disc_file && (disc_.disc_file("ItCo.usd", out) || disc_.disc_file("ItCo.dat", out));
}

// What each of an item kind's states plays, from the program's tables (Item_80267978's: 0x3C a kind, its first word
// the kind's states, 0x10 each, whose first word is the index into the article's state list).
std::vector<int8_t> EffectWorld::item_states(int kind) const {
  std::vector<int8_t> out;
  uint32_t table = 0;
  if (kind < 0x2B) table = 0x803F14C4u + 0x3Cu * (uint32_t)kind;
  else if (kind < 0xA1) table = 0x803F3100u + 0x3Cu * (uint32_t)(kind - 0x2B);
  else if (kind < 0xD0) table = 0x803F23CCu + 0x3Cu * (uint32_t)(kind - 0xA1);
  else if (kind < 0xEE) table = 0x803F4D20u + 0x3Cu * (uint32_t)(kind - 0xD0);
  auto word = [&](uint32_t at, uint32_t* w) {
    uint8_t b[4];
    if (!disc_.dol_read || at < 0x80003000u || at > 0x817FFFFCu || !disc_.dol_read(at, b, 4)) return false;
    *w = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    return true;
  };
  uint32_t states = 0, w = 0;
  if (!table || !word(table, &states)) return out;
  for (uint32_t s = 0; s < 32 && word(states + 0x10 * s, &w) && (w == 0xFFFFFFFFu || w < (uint32_t)kArticleAnims); ++s)
    out.push_back((int8_t)(int32_t)w);
  return out;
}

bool EffectWorld::add_article(Canvas& canvas, const Archive& d, uint32_t& base, uint32_t art, int kind, int fighter) {
  uint32_t desc = 0, joint = 0, attr = 0, w = 0;
  if (!d.pointer(art + 0x10, &desc) || !d.pointer(desc, &joint)) return false;
  if (!base) base = canvas.upload_raw(d.bytes(0, d.size()), d.size());
  if (!base) return false;
  FighterArticle a;
  a.model = std::make_unique<HsdModel>();
  if (!a.model->load_at(canvas, d, joint, base)) return false;
  a.data = &d;
  a.fighter = fighter;
  d.pointer(art + 4, &a.special);
  if (d.pointer(art, &attr)) {
    a.item = attr;
    if (const uint8_t* b = d.bytes(attr, 2)) a.attr1 = b[1];
    if (d.u32(attr + 0x0C, &w)) a.spin = f32a(w);
    if (d.u32(attr + 0x60, &w)) { const float s = f32a(w); if (s > 0.01f && s < 100.0f) a.scale = s; }
  }
  // The joint it is held by (the model desc's +4 count and +8 id: get_bone_by_id) and the
  // joint it spins on (+0xC bits 6..7: so many children down, it_80274A64).
  uint32_t bones = 0, attach = 0, bits = 0;
  d.u32(desc + 4, &bones);
  d.u32(desc + 8, &attach);
  d.u32(desc + 0xC, &bits);
  int j = 0;
  if (bones) j = (int)attach;
  else for (uint32_t s = 0; s < attach && j >= 0; ++s) j = child_joint(*a.model, j);
  a.held = j >= 0 && j < (int)a.model->joints().size() ? j : 0;
  int sj = 0;
  for (uint32_t s = 0; s < ((bits >> 6) & 3) && sj >= 0; ++s) sj = child_joint(*a.model, sj);
  a.spin_joint = sj >= 0 ? sj : 0;
  // Its states' animations (the article's +0xC: joint, material, shape and script, 0x10 each).
  uint32_t states = 0;
  if (d.pointer(art + 0x0C, &states))
    for (int s = 0; s < kArticleAnims && states + 0x10u * (uint32_t)(s + 1) <= d.size(); ++s) {
      d.pointer(states + 0x10u * (uint32_t)s, &a.anims[s]);
      d.pointer(states + 0x10u * (uint32_t)s + 4, &a.matanims[s]);
      d.pointer(states + 0x10u * (uint32_t)s + 0xC, &a.scripts[s]);
    }
  a.states = item_states(kind);
  // Mr. Game & Watch's (it_8027CE64): the first word of its own attributes lists the body's joints and the outline's.
  uint32_t lists = 0;
  if (fighter == 24 && a.special && d.pointer(a.special, &lists))
    for (int k = 0; k < 2; ++k) {
      uint16_t n = 0;
      uint32_t list = 0;
      if (!d.u16(lists + 8 * k, &n) || !d.pointer(lists + 8 * k + 4, &list)) continue;
      if (const uint8_t* b = d.bytes(list, n)) (k ? a.line_joints : a.body_joints).assign(b, b + n);
    }
  articles_[kind] = std::move(a);
  return true;
}

int EffectWorld::article_anim(const replay::ItemFrame& it) const {
  auto found = articles_.find(it.kind);
  if (found == articles_.end()) {   // one drawn by code of its own
    if (!item_facts_.count(it.kind) || it.kind < kFirstKind || it.kind > kLastKind) return -1;
    const StateAnims& own = kStateAnims[it.kind - kFirstKind];
    return it.state < own.n ? own.anim[it.state] : -1;
  }
  const FighterArticle& art = found->second;
  if (!art.states.empty() || art.fighter < 0) return it.state < art.states.size() ? art.states[it.state] : -1;
  const StateAnims& sa = kStateAnims[it.kind - kFirstKind];
  return it.state < sa.n ? sa.anim[it.state] : -1;
}

// The shakes the fighters' items ask for in their own scripts (it_80278F2C: effects 0x513 to 0x515), such as Yoshi's
// egg bursting.
void EffectWorld::code_quakes(const replay::ItemFrame& it, int was, int32_t frame, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out) {
  // Thunder's head meets the ground (itPikachuthunder_UnkMotion1_Coll): small. Its tail came in the same frame, after it.
  if ((it.kind == 0x51 || it.kind == 0x52) && was == 1 && it.state == 2) {
    for (const auto& o : walk.items) if (o.first < it.spawn && o.first + 4 > it.spawn && walk.born.count(o.first) && walk.born[o.first] == walk.born[it.spawn]) return;
    const replay::FighterFrame* by = it.owner >= 0 && it.owner < 4 ? frames_->at(it.owner, 0, frame) : nullptr;
    if (by && (by->character == 12 || by->character == 23) && (by->action == 361 || by->action == 365)) return;   // (it met its user instead)
    if (by && by->action > 0x0B && !(by->action >= 0xDF && by->action <= 0xF3)) out.push_back({frame, 1});
  }
  if (was < 0) walk.born[it.spawn] = frame;
  if (it.owner < 0 || it.owner > 3) return;
  // Din's Fire (it_802C46C4): by how long it grew (its attributes +4 at most) for the blast's +0.
  auto setting = [&](int kind, uint32_t offset, float usual) {
    auto a = articles_.find(kind);
    uint32_t w = 0;
    float v = usual;
    if (a != articles_.end() && a->second.data && a->second.special && a->second.data->u32(a->second.special + offset, &w)) std::memcpy(&v, &w, 4);
    return v > 0.0f && v < 10000.0f ? v : usual;
  };
  if (it.kind == 0x6C && it.state == 1 && walk.born.count(it.spawn)) walk.charge[it.owner] = frame - walk.born[it.spawn] + 1;
  // PK Flash (it_802AFA70): the same, by its own attributes.
  if (it.kind == 0x44 && it.state == 1 && walk.born.count(it.spawn)) walk.charge[it.owner] = frame - walk.born[it.spawn] + 1;
  if (it.kind == 0x4E && was < 0) {
    const float grown = std::min((float)walk.charge[it.owner], setting(0x44, 4, 60.0f)) / setting(0x4E, 0, 60.0f);
    if (grown > 0.65f) out.push_back({frame - 1, grown > 0.85f ? 2 : 1});   // (early in the frame)
  }
  if (it.kind == 0x6D && was < 0) {
    const float grown = std::min((float)walk.charge[it.owner], setting(0x6C, 4, 60.0f)) / setting(0x6D, 0, 60.0f);
    if (grown >= 0.625f) out.push_back({frame - 1, grown < 0.8125f ? 1 : 2});   // (early in the frame)
  }
}

void EffectWorld::item_quakes(int32_t from, int32_t to, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out) {
  if (!frames_) return;
  auto& known = walk.known;
  auto& now = walk.items;
  for (int32_t frame = std::max(from, frames_->first); frame <= to && (size_t)(frame - frames_->first) < frames_->items.size(); ++frame) {
    const auto& items = frames_->items[(size_t)(frame - frames_->first)];
    for (const replay::ItemFrame& it : items) {
      auto at = now.find(it.spawn);
      if (at != now.end() && at->second == it.state) continue;
      const int was = at != now.end() ? at->second : -1;
      now[it.spawn] = it.state;
      code_quakes(it, was, frame, walk, out);
      auto found = articles_.find(it.kind);
      if (found == articles_.end() || !found->second.data) continue;
      // A bomb going off (itLinkbomb state 5, itBombhei 11).
      if (((it.kind == 0x3A || it.kind == 0x3B) && it.state == 5) || (it.kind == 0x06 && it.state == 11)) {
        Gust g;
        g.from = frame; g.life = 120; g.at[0] = it.x; g.at[1] = it.y; g.strength = 1.0f; g.fade = 0.02f; g.pulse = 1.0471976f;
        match_gusts().push_back(g);
      }
      const int key = (int)it.kind << 8 | it.state;
      auto k = known.find(key);
      if (k == known.end()) {
        k = known.emplace(key, std::vector<std::pair<int, int>>()).first;
        const int anim = article_anim(it);
        const uint32_t script = anim >= 0 && anim < kArticleAnims ? found->second.scripts[anim] : 0;
        ScriptRun run;
        if (script) run.start(script);
        for (int f = 0; f < 240 && run.pc; ++f)
          run.step(*found->second.data, (float)f, f ? 1.0f : 0.0f, item_event_words, [&](int op, const uint32_t* w, int) {
            const int gfx = (int)(w[1] >> 16);
            if (op == 10 && gfx >= 0x513 && gfx <= 0x515) k->second.push_back({f, gfx - 0x512});
          });
      }
      for (const auto& q : k->second) walk.due.push_back({frame + q.first, it.spawn, it.state, q.second});
    }
    for (size_t i = 0; i < walk.due.size();) {   // (as long as it stays in the state)
      const QuakeWalk::Due d = walk.due[i];
      if (d.frame > frame) { ++i; continue; }
      for (const replay::ItemFrame& b : items)
        if (b.spawn == d.spawn && b.state == d.state) { out.push_back({frame, d.kind}); break; }
      walk.due.erase(walk.due.begin() + (std::ptrdiff_t)i);
    }
  }
}

bool EffectWorld::item_hit(int kind, int state, int* element, int* severity, int* sound) const {
  auto found = articles_.find(kind);
  const Archive* data = found != articles_.end() ? found->second.data : nullptr;
  uint32_t script = 0;
  if (data) {
    replay::ItemFrame it;
    it.kind = (uint16_t)kind;
    it.state = (uint8_t)state;
    const int anim = article_anim(it);
    if (anim >= 0 && anim < kArticleAnims) script = found->second.scripts[anim];
  } else if (auto own = item_facts_.find(kind); own != item_facts_.end()) {   // a laser, a turnip
    replay::ItemFrame it;
    it.kind = (uint16_t)kind;
    it.state = (uint8_t)state;
    const int anim = article_anim(it);
    data = own->second.data;
    if (anim >= 0 && anim < 8) script = own->second.scripts[anim];
  } else {   // an item of the common file's (a Bob-omb)
    auto common = common_items_.find(kind);
    if (common == common_items_.end() || !common->second.states || !item_archive_) return false;
    data = item_archive_.get();
    const std::vector<int8_t> states = item_states(kind);
    const int s = state & 0xFF, anim = (size_t)s < states.size() ? states[(size_t)s] : -1;
    if (anim >= 0) data->pointer(common->second.states + 0x10u * (uint32_t)anim + 0xC, &script);
  }
  ScriptRun run;
  if (script) run.start(script);
  bool have = false;
  for (int f = 0; f < 240 && !have && run.pc; ++f)
    run.step(*data, (float)f, f ? 1.0f : 0.0f, item_event_words, [&](int op, const uint32_t* w, int) {
      if (op != 11 || have) return;   // it_802790C0
      *element = (int)((w[4] >> 18) & 0x1F);
      *severity = (int)((w[4] >> 6) & 7);
      if (sound) *sound = (int)((w[4] >> 2) & 15);
      have = true;
    });
  // (The state it went to by hitting has none: the first of its states that hits.)
  for (int s = 0; s < 32 && !have && state < 256; ++s) have = s != state && item_hit(kind, 256 + s, element, severity, sound);
  return have;
}

// The particle keys of an item's own animation (a fireball's flames, PK Flash's sparks), on its joints as it moves.
void EffectWorld::article_keys(const replay::ItemFrame& it, int32_t frame) {
  auto found = articles_.find(it.kind);
  if (found == articles_.end() || !found->second.data || !found->second.model) return;
  const int anim = article_anim(it);
  const bool on = anim >= 0 && anim < kArticleAnims && found->second.anims[anim];
  const int key = (int)it.kind << 8 | (anim & 0xFF);
  auto have = article_keys_.find(key);
  if (have == article_keys_.end()) {
    have = article_keys_.emplace(key, std::vector<PtclKey>()).first;
    if (on) read_ptcl_keys(*found->second.data, found->second.anims[anim], found->second.model->joints(), have->second);
  }
  auto held = key_joints_.find(it.spawn);
  const bool cape = it.kind == 0x53 || it.kind == 0x54;
  if (have->second.empty() && held == key_joints_.end() && !cape) return;
  int age = 0;
  for (const replay::ItemFrame* b; age < 3600 && (b = item_on(frame - age - 1, it.spawn)) && b->state == it.state;) ++age;
  HsdModel* m = nullptr;
  auto place = [&](int joint) {
    if (!m) m = pose_article(it);
    if (!m || (size_t)joint >= m->joints().size()) return PsJointRef();
    PsJointRef& j = key_joints_[it.spawn][joint];
    if (!j) j = std::make_shared<PsJoint>();
    j->mtx = m->joints()[(size_t)joint].world;
    j->root_pos[0] = it.x; j->root_pos[1] = it.y; j->root_pos[2] = 0.0f;
    return j;
  };
  if (held != key_joints_.end()) for (auto& j : held->second) if (j.second && j.second.use_count() > 1) place(j.first);
  // The cape's sparkles, as its own script asks for them (itMariocape_UnkMotion1_Anim): 0x47E, then 0x47D.
  if (cape)
    for (const int n : {7, 11})
      if (item_on(frame - n, it.spawn) && !item_on(frame - n - 1, it.spawn))
        if (PsJointRef j = place(n == 7 ? 6 : 16)) ps_.generator_attached(0, 1, n == 7 ? 0x3F1 : 0x3F0, j);
  const float to = (float)age, from = to - 1.0f;
  for (const PtclKey& k : have->second) {
    bool fire;
    if (age == 0) fire = k.frame <= 0.0f;
    else if (k.loop && k.end > 0.0f && to >= k.end) {
      const float a = std::fmod(from, k.end), b = std::fmod(to, k.end);
      fire = a <= b ? (k.frame > a && k.frame <= b) : (k.frame > a || k.frame <= b);
    } else fire = k.frame > from && k.frame <= to;
    if (fire && k.bank != 0x1E) if (PsJointRef j = place(k.joint)) spawn_particle_effect(k.bank, k.id, j);
  }
}

HsdModel* EffectWorld::pose_article(const replay::ItemFrame& it) {
  auto found = articles_.find(it.kind);
  if (found == articles_.end() || !found->second.model || !frames_) return nullptr;
  const FighterArticle& art = found->second;
  HsdModel& m = *art.model;
  auto item_at = [&](int32_t f, uint32_t spawn) -> const replay::ItemFrame* {
    if (f < frames_->first || (size_t)(f - frames_->first) >= frames_->items.size()) return nullptr;
    for (const replay::ItemFrame& b : frames_->items[(size_t)(f - frames_->first)]) if (b.spawn == spawn) return &b;
    return nullptr;
  };
  m.reset_pose();
  for (auto& j : m.joints()) j.hidden = (j.flags & JOBJ_HIDDEN) != 0;
  // How long it has been in this state (0 on its first frame), and since it was made.
  int age = 0, life = 0;
  bool same = true;
  for (int32_t g = frame_ - 1; g >= frame_ - 3600; --g) {
    const replay::ItemFrame* b = item_at(g, it.spawn);
    if (!b) break;
    if (b->state != it.state) same = false;
    if (same) ++age;
    ++life;
  }
  const int anim = article_anim(it);
  const float rate = it.kind == 0xD2 && it.state == 4 ? 2.0f : 1.0f;   // (a Shy Guy fleeing)
  auto special = [&](uint32_t at) { uint32_t w = 0; if (art.special) art.data->u32(art.special + at, &w); return w; };
  float anim_frame = rate * (float)age;
  if (it.kind == 0x5E) anim_frame += 1.0f;   // the Charge Shot's animation, a step ahead held and fired (checked by drawing)
  // Link's and Young Link's boomerangs (itlinkboomerang.c): the frame it was thrown on, and its spin, attrs +0x30
  // frames a frame going out and one coming back, starting again as it slows (state 2).
  const bool boomerang = (it.kind == 0x3C || it.kind == 0x3D) && it.state >= 1;
  int32_t thrown = frame_;
  if (boomerang) {
    for (const replay::ItemFrame* b; thrown > frame_ - 3600 && (b = item_at(thrown - 1, it.spawn)) && b->state != 0;) --thrown;
    const float out = f32a(special(0x30));
    int before = 0;
    anim_frame = 0.0f;
    for (int32_t g = thrown; g <= frame_; ++g) {
      const int s = item_at(g, it.spawn)->state;
      if (s != before && (s != 3 || before == 1)) anim_frame = 0.0f;
      else anim_frame += s == 3 ? 1.0f : out;
      before = s;
    }
  }
  // Link's and Young Link's bombs (itlinkbomb.c): the fuse (joint 3) burns down a step a frame, and from
  // attrs +0xC frames before the end the bomb flashes (the article's state 3) whatever it is doing.
  const bool bomb = (it.kind == 0x3A || it.kind == 0x3B) && art.special && it.state != 5;
  uint32_t bomb_life = 0, bomb_flash = 0;
  if (bomb) { art.data->u32(art.special, &bomb_life); art.data->u32(art.special + 0xC, &bomb_flash); }
  if (bomb && bomb_flash && it.timer < (float)bomb_flash) {
    const float at = (float)bomb_flash - 1.0f - it.timer;
    if (art.anims[3]) apply_anim_joint(*art.data, art.anims[3], at, m, false);
    if (art.matanims[3]) m.apply_texture_animation(*art.data, art.matanims[3], at);
  } else if (anim >= 0 && anim < kArticleAnims) {
    if (art.anims[anim]) apply_anim_joint(*art.data, art.anims[anim], anim_frame, m, art.fighter < 0);
    if (art.matanims[anim]) m.apply_texture_animation(*art.data, art.matanims[anim], anim_frame, art.fighter < 0);
    if (bomb && bomb_life > bomb_flash && m.pose().size() > 3) {
      const float burnt = std::max(0.0f, (float)bomb_life - it.timer) / (float)(bomb_life - bomb_flash);
      m.pose()[3].pos[1] -= 2.8000002f * art.scale * burnt;
      m.pose()[3].rot[0] -= 0.15707964f * art.scale * burnt;
    }
  }
  for (uint8_t j : art.line_joints) if (j < m.joints().size()) m.joints()[j].hidden = true;
  if (hidden_state(it.kind, it.state)) return nullptr;
  const bool turns = (art.attr1 & 0x20) != 0;
  auto& top = m.pose()[0];
  top.pos[0] = it.x; top.pos[1] = it.y; top.pos[2] = 0;
  if (turns) top.rot[1] = kHalfPi * it.facing;
  if (it.kind == 0xD2) {   // a Shy Guy (itheiho.c): off the plane, facing right or left
    top.pos[2] = 2.0f;
    top.rot[1] = it.facing < 0.0f ? 2.0f * kHalfPi : 0.0f;
    // Its own joint's travel moves the item itself (itUpdateVelocityFromBone); as it turns back (states 1 and 4) it
    // comes round over 20 frames.
    if (m.pose().size() > 1 && (it.state == 1 || it.state == 4)) m.pose()[1].pos[0] = m.pose()[1].pos[1] = m.pose()[1].pos[2] = 0.0f;
    if (it.state == 1 || it.state == 4)
      for (int k = 1; k <= 20; ++k) {
        const replay::ItemFrame* b = item_at(frame_ - k, it.spawn);
        if (!b) break;
        if ((b->facing < 0.0f) == (it.facing < 0.0f)) continue;
        top.rot[1] = (b->facing < 0.0f ? 2.0f * kHalfPi : 0.0f) + 0.15707964f * (float)(k - 1);
        break;
      }
  }
  top.scale[0] = top.scale[1] = top.scale[2] = art.scale;
  // The way it last went (from the frame before to this one, or the last frame it moved).
  auto travel = [&](float& dx, float& dy) {
    const replay::ItemFrame* c = &it;
    for (int32_t g = frame_; g > frame_ - 600 && c; --g) {
      const replay::ItemFrame* b = item_at(g - 1, it.spawn);
      if (!b) break;
      dx = c->x - b->x; dy = c->y - b->y;
      if (dx * dx + dy * dy > 1e-8f) return true;
      c = b;
    }
    dx = c->vx; dy = c->vy;
    return dx * dx + dy * dy > 1e-8f;
  };
  FighterModel* holder = nullptr;   // the fighter it belongs to, posed for this frame
  for (Track& t : tracks_)
    if (t.present && (it.owner < 0 || t.port == it.owner) && same_fighter(t.now.character, art.fighter)) { holder = posed(t); if (holder) break; }
  if (is_arrow(it.kind) && it.state >= 1) {
    // Link's and Young Link's arrows (itlinkarrow.c): at the archer's size (xC0, ftLib_GetModelScale),
    // pointed along their flight (x94, worked out from the place before, at most attrs +0x20 from
    // level); stuck in the floor (state 4) they show for attrs +0x18 frames (the life it_802A9458
    // gives them), then it_8026BB44 hides them.
    const float s = holder ? holder->scale() : 1.0f;
    top.scale[0] = top.scale[1] = top.scale[2] = s;
    float dx = 0, dy = 0, angle = 0;
    if (travel(dx, dy)) angle = it.facing >= 0.0f ? std::atan2(dy, dx) : -std::atan2(dy, -dx);
    uint32_t w = 0;
    if (art.special && art.data->u32(art.special + 0x20, &w)) { const float lim = f32a(w); if (lim > 0.0f) angle = std::clamp(angle, -lim, lim); }
    top.rot[2] = angle;
    if (it.state == 4 && art.special && art.data->u32(art.special + 0x18, &w) && (float)age >= f32a(w)) return nullptr;
  }
  const int inner = child_joint(m, 0), innermost = inner > 0 ? child_joint(m, inner) : -1;
  auto size_joint = [&](int j, float s) { if (j > 0) for (float& x : m.pose()[(size_t)j].scale) x = s; };
  if (it.kind == 0x4C || it.kind == 0x4D) {   // the bows (itlinkbow.c): at the archer's size
    if (holder) top.scale[0] = top.scale[1] = top.scale[2] = holder->scale();
  } else if (it.kind == 0x50) {
    // The needles in Sheik's hand (itseakneedleheld.c): at her size, as many as she has charged.
    if (holder) size_joint(inner, holder->scale());
    int have = 6;
    for (const Track& t : tracks_)
      if (t.present && t.port == it.owner && t.now.character == 7 && frames_) {
        const size_t i = (size_t)(frame_ - frames_->first);
        if (i < t.charge.size()) have = t.charge[i];
      }
    int n = 0;
    for (size_t j = 1; j < m.joints().size(); ++j)
      if (m.joints()[j].parent == inner && n++ >= have) m.joints()[j].hidden = true;
  } else if (it.kind == 0x5E || (it.kind == 0x70 && it.state != 9)) {
    // The Charge Shot and the Shadow Ball (itsamuschargeshot.c, itmewtwoshadowball.c): attrs +0x18 to +0x1C big by
    // how far charged, of 7 (Slippi's fourth misc byte: Item +0xDEF).
    const float least = f32a(special(0x18)), most = f32a(special(0x1C));
    if (innermost > 0) {
      size_joint(innermost, least + (float)std::min<int>(it.misc[3], 7) * (most - least) / 7.0f);
      if (it.kind == 0x70 && it.state == 0 && holder)
        for (float& x : m.pose()[(size_t)innermost].pos) x *= -holder->scale();
    }
  } else if (it.kind == 0x43) {   // PK Fire's pillar (itnesspkfirepillar.c): it shrinks to attrs +8 over its life
    const float life_all = f32a(special(0)), end = f32a(special(8));
    if (life_all > 0.0f)
      for (float& x : top.scale) x *= end + std::min(it.timer + 1.0f, life_all) * (1.0f - end) / life_all;
  } else if (boomerang && inner > 0) {
    // Turned the way it flies (as it goes on from the throw's own frame); the joint under it as the hand was that
    // threw it, the frame before, its Z turned over in the first
    // attrs +8 frames of coming back.
    const replay::ItemFrame* after = frame_ == thrown ? item_at(frame_ + 1, it.spawn) : nullptr;
    const float way = after ? std::atan2(after->vy, after->vx) : std::atan2(it.vy, it.vx);
    top.rot[2] = it.facing >= 0.0f ? way : way - 2.0f * kHalfPi;
    Throw& th = throws_[it.spawn];
    if (th.frame != thrown) {
      th = {};
      th.frame = thrown;
      const Hold* h = hold_of(it.kind, 0);
      for (Track& t : tracks_) {
        if (!h || !t.present || t.port != it.owner || !same_fighter(t.now.character, art.fighter)) continue;
        FighterModel* fm = model_of(t);
        if (!fm || !pose_replay_fighter(*fm, *frames_, t.port, t.follower, thrown - 1)) continue;
        t.posed = INT32_MIN;   // (this frame's pose again when next asked for)
        const int bone = fm->common_bone(h->part);
        if (bone >= 0 && (size_t)bone < fm->model().joints().size()) turn_of(fm->model().joints()[(size_t)bone].world, th.rot);
        break;
      }
    }
    auto& child = m.pose()[(size_t)inner];
    std::memcpy(child.rot, th.rot, sizeof child.rot);
    const uint32_t over = special(8);
    if (it.state == 3 && over) child.rot[2] *= 1.0f - 2.0f * (float)std::min<uint32_t>((uint32_t)age + 1, over) / (float)over;
  }
  if (it.kind == 0x4F) {
    // Sheik's thrown needles (itseakneedlethrown.c): the child turned along the way they go.
    float dx = 0, dy = 0;
    const int child = child_joint(m, 0);
    if (child > 0 && travel(dx, dy)) m.pose()[(size_t)child].rot[0] = -it.facing * std::atan2(dy, dx);
  }
  // Held: the held joint on the holder's bone (the root where the item is, as the game keeps it).
  if (const Hold* h = hold_of(it.kind, it.state)) {
    for (Track& t : tracks_) {
      if (!t.present || (it.owner >= 0 && t.port != it.owner) || !same_fighter(t.now.character, art.fighter)) continue;
      FighterModel* fm = posed(t);
      if (!fm) continue;
      if (!held_item_shown(*fm, *frames_, it, frame_)) return nullptr;
      const int bone = h->bone >= 0 ? fm->bone_joint(h->bone) : fm->common_bone(h->part);
      if (bone < 0 || (size_t)bone >= fm->model().joints().size()) continue;
      const int hj = std::clamp(art.held, 0, (int)m.joints().size() - 1);
      m.compute();
      m.compute_pinned(Mtx34(), hj, pinned_to(m.joints()[(size_t)hj].world, fm->model().joints()[(size_t)bone].world));
      return &m;
    }
    return nullptr;
  }
  // The spin from when it was made (it_80274658 at the spawn, it_80274A64 each frame after): its
  // step's sign from the way it faces and goes then.
  if (art.spin != 0.0f) {
    const replay::ItemFrame* first = item_at(frame_ - life, it.spawn);
    if (!first) first = &it;
    float step = 0.01f * art.spin * (0.017453292f * spin_step_);
    const int dir1 = first->facing < 0.0f ? -1 : 1, dir2 = first->vx < 0.0f ? -1 : 1;
    if (dir1 != dir2) step = -step;
    if (!turns) step *= -first->facing;
    float angle = step * (float)(life + 1);
    if (it.kind == 0x56) {
      // Yoshi's egg (it_802B28C8): from the throw on, by how long B was held (attributes +0x10C and +0x110 a frame),
      // which the speed it was thrown with tells (+0xFC and +0x100 a frame, times the article's throw speed).
      const replay::ItemFrame* at = &it;
      int flown = 0;
      for (const replay::ItemFrame* b; (b = item_at(frame_ - flown - 1, it.spawn)) && b->state == 1;) { at = b; ++flown; }
      uint32_t attr = 0, w = 0;
      float throw_speed = 1.0f, held = 0.0f, deg = 0.0f;
      if (art.item && art.data->u32(art.item + 4, &w)) throw_speed = f32a(w);
      if (art.data->root_at(0, &attr) && art.data->pointer(attr + 4, &attr)) {
        auto own = [&](uint32_t o) { uint32_t v = 0; art.data->u32(attr + o, &v); return f32a(v); };
        if (own(0x100) > 0.0f && throw_speed > 0.0f)
          held = std::max(0.0f, std::round((std::sqrt(at->vx * at->vx + at->vy * at->vy) / throw_speed - own(0xFC)) / own(0x100)));
        deg = own(0x10C) + own(0x110) * held;
      }
      step = 0.01f * art.spin * (0.017453292f * deg) * ((at->facing < 0.0f) != (at->vx < 0.0f) ? -1.0f : 1.0f);
      if (!turns) step *= -at->facing;
      angle = it.state == 1 ? step * (float)flown : 0.0f;
    }
    if (it.kind == 0x3A || it.kind == 0x3B) {
      // A bomb is held first. Flying (states 2 and 3) Item_ApplyFallingPhysics sets the turn again each frame, by
      // the way it goes and faces then; falling off an edge (1) it keeps the last one, on the ground (4) it stops.
      angle = step = 0.0f;
      int32_t from = frame_;
      for (const replay::ItemFrame* b; (b = item_at(from - 1, it.spawn)) && b->state != 0;) --from;
      for (int32_t g = from; g <= frame_; ++g) {
        // As it was going into the frame (a bounce shows from the next one); let go by a hit (3) it turns at once,
        // thrown (2) from the frame after.
        const replay::ItemFrame* now = item_at(g, it.spawn);
        const replay::ItemFrame* b = g > from ? item_at(g - 1, it.spawn) : now;
        if ((b->state == 2 && g > from) || b->state == 3) {
          step = 0.01f * art.spin * (0.017453292f * spin_step_) * ((b->facing < 0.0f) != (b->vx < 0.0f) ? -1.0f : 1.0f);
          if (!turns) step *= -b->facing;
        }
        if (b->state != 4) angle += step;
      }
    }
    auto& sp = m.pose()[(size_t)std::clamp(art.spin_joint, 0, (int)m.pose().size() - 1)];
    const int axis = (art.attr1 >> 6) & 3;
    sp.rot[axis == 0 ? 2 : axis == 1 ? 0 : 1] += angle;
  }
  m.compute();
  return &m;
}

}  // namespace launcher
