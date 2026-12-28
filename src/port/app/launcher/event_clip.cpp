// See event_clip.h. The file: "EVC1", player (u8), from and to (s32), zoom, x, y (float), all big-endian, then the
// stream's events, each its command (0 ends), a mask of the payload's bytes that differ from the last payload of the
// same command and character, and those bytes. The first is 0x35 with its length after it (it gives the others').
// 0x50 and 0x51 are ours: a pole of Slalom's, and the lava's height.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_clip.h"
#include <algorithm>
#include <cstring>
#include <map>
#include "canvas.h"
#include "hsd_anim.h"
#include "launcher.h"

namespace launcher {
namespace {
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float bef(const uint8_t* p) { const uint32_t v = be32(p); float f; std::memcpy(&f, &v, 4); return f; }
}  // namespace

bool open_clip(const uint8_t* b, size_t size, EventClip& out) {
  out = EventClip{};
  constexpr size_t kHead = 25;
  if (!b || size < kHead + 2 || std::memcmp(b, "EVC1", 4) != 0) return false;
  out.player = b[4] & 3;
  out.from = (int32_t)be32(b + 5);
  out.to = (int32_t)be32(b + 9);
  out.zoom = bef(b + 13);
  out.x = bef(b + 17);
  out.y = bef(b + 21);
  size_t at = kHead;
  if (out.to < out.from || out.to - out.from > 36000 || b[at] != 0x35) return false;
  const size_t sizes = b[at + 1];
  if (at + 1 + sizes > size) return false;
  size_t length[256] = {};
  for (size_t i = 1; i + 2 < sizes; i += 3) length[b[at + 1 + i]] = (size_t)b[at + 2 + i] << 8 | b[at + 3 + i];
  out.stream.assign(b + at, b + at + 1 + sizes);
  at += 1 + sizes;
  out.pads.resize((size_t)(out.to - out.from + 1));
  std::map<int, std::vector<uint8_t>> last;
  while (at < size && b[at] != 0) {
    const uint8_t command = b[at++];
    const size_t n = length[command], mask = (n + 7) / 8;
    if (n == 0 || at + 1 + mask > size) return false;
    const int who = b[at++];
    std::vector<uint8_t>& p = last[command << 8 | who];
    p.resize(n);
    const uint8_t* m = b + at;
    at += mask;
    for (size_t i = 0; i < n; ++i) {
      if (!(m[i >> 3] >> (i & 7) & 1)) continue;
      if (at >= size) return false;
      p[i] = b[at++];
    }
    if (command == 0x50 && n == 7) {   // a pole's frame, its place in hundredths, its state
      out.poles.push_back({(int32_t)be32(&p[0]), (int16_t)(p[4] << 8 | p[5]) / 100.0f, p[6] & 3, (p[6] & 16) == 0});
      continue;
    }
    if (command == 0x51 && n == 6) {
      out.lava.emplace_back((int32_t)be32(&p[0]), (int16_t)(p[4] << 8 | p[5]) / 100.0f);
      continue;
    }
    out.stream.push_back(command);
    out.stream.insert(out.stream.end(), p.begin(), p.end());
    if (command == 0x37 && n >= 0x42 && p[4] == out.player && p[5] == 0) {   // a pre-frame event: the offsets count the command
      const int32_t frame = (int32_t)be32(&p[0]);
      if (frame < out.from || frame > out.to) continue;
      ClipPad& c = out.pads[(size_t)(frame - out.from)];
      c.buttons = (uint16_t)(p[0x30] << 8 | p[0x31]);
      c.trigger_l = bef(&p[0x32]);
      c.trigger_r = bef(&p[0x36]);
      c.stick_x = (int8_t)p[0x3A];
      c.stick_y = (int8_t)p[0x3F];
      c.sub_x = (int8_t)p[0x40];
      c.sub_y = (int8_t)p[0x41];
    }
  }
  return at < size;
}

bool Menu::clip_load(Canvas& c, const EventClip& clip) {
  clip_only_ = true;
  preview_frames_ = replay::Frames{};
  live_ = std::make_unique<replay::LiveFrames>();
  live_->set_target(&preview_frames_);
  live_->append(clip.stream.data(), clip.stream.size());
  if (!live_->started() || live_->broken() || preview_frames_.last < clip.to || preview_frames_.first > clip.from) return false;
  const std::vector<uint8_t> none((size_t)kLiveUnder * kLiveUnder * 4);
  highlights_under_ = c.upload(none.data(), none.size(), kLiveUnder, kLiveUnder, RGBA8);
  if (!highlights_under_) return false;
  clip_ = &clip;
  clip_poles_.reset();
  if (!clip.poles.empty() && clip_pole_archive_.load(clip.pole_file)) {
    uint32_t at = 0, joint = 0;   // slalom.c WavedashAssets: the pole's joints, then its animations for each state
    auto model = std::make_unique<HsdModel>();
    if (clip_pole_archive_.root("wavedash", &at) && clip_pole_archive_.pointer(at + 8, &joint) && model->load_at(c, clip_pole_archive_, joint))
      clip_poles_ = std::move(model);
  }
  load_preview_match(c, live_->summary(), false);
  if (!preview_ok_) return false;
  live_shown_ = clip.from;
  clip_lava(clip.from);
  highlights_seek(live_shown_);   // (and posed: the first pose is the longest)
  return true;
}

void Menu::clip_draw(Canvas& c, float x0, float y0, float x1, float y1, const EventClip& clip, int32_t frame, float bright) const {
  clip_zoom_[0] = std::max(clip.zoom, 1.0f);
  clip_zoom_[1] = clip.x;
  clip_zoom_[2] = clip.y;
  clip_lava(frame);
  highlights_draw(c, x0, y0, x1, y1, frame, bright);
}

// What the event itself puts there, at a frame: the lava before the stage is posed, the poles as they are drawn.
void Menu::clip_lava(int32_t frame) const {
  for (const auto& l : clip_->lava) if (l.first == frame) { preview_stage_.set_acid(l.second); return; }
}
void Menu::clip_poles(Canvas& c, const View3D& view, int32_t frame) const {
  if (!clip_poles_) return;
  const Archive& a = clip_pole_archive_;
  uint32_t assets = 0, anims = 0, colours = 0;
  if (!a.root("wavedash", &assets) || !a.pointer(assets + 12, &anims) || !a.pointer(assets + 16, &colours)) return;
  for (const EventClip::Pole& p : clip_->poles) {
    if (p.frame != frame) continue;
    int32_t since = 0;   // in this state
    for (const EventClip::Pole& q : clip_->poles)
      if (q.x == p.x && q.state == p.state && q.frame < frame) ++since;
    HsdModel& m = *clip_poles_;
    m.reset_pose();
    uint32_t anim = 0;
    if (a.pointer(anims + 4 * (uint32_t)p.state, &anim)) apply_anim_joint(a, anim, (float)since, m, false);
    if (a.pointer(colours + 4 * (uint32_t)p.state, &anim)) m.apply_texture_animation(a, anim, (float)since);
    if (m.pose().empty()) continue;
    HsdModel::Srt& top = m.pose()[0];   // slalom.c Pole_Scale, Pole_ScaleQueued; it stands on Final Destination, at 0
    const float wide = p.next ? 0.1f : 0.15f, size[3] = {wide, p.next ? 0.2f : 1.0f, wide}, at[3] = {p.x, 0, 0};
    for (int k = 0; k < 3; ++k) { top.scale[k] = size[k]; top.pos[k] = at[k]; }
    m.compute();
    m.draw(c, view);
  }
}

}  // namespace launcher
