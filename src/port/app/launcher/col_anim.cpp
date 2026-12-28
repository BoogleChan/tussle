// Melee's colour animations (see col_anim.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "col_anim.h"

#include <climits>

namespace launcher {

bool ColAnimTable::entry(int index, uint32_t* script, uint8_t* priority, uint8_t* flag) const {
  if (!archive || !table || index < 0 || (count > 0 && index >= count)) return false;
  const uint32_t at = table + 8u * (uint32_t)index;
  const uint8_t* b = archive->bytes(at + 4, 2);
  if (!b) return false;
  if (priority) *priority = b[0];
  if (flag) *flag = b[1];
  uint32_t s = 0;
  const bool has = archive->pointer(at, &s);
  if (script) *script = has ? s : 0;
  return true;
}

void ColAnim::clear() {
  ptr_ = 0;
  frames_ = 0;
  index_ = 0;
  color_on = light_on = false;
}

bool ColAnim::start(const ColAnimTable& t, int index, int frames) {
  uint8_t cur = 0, next = 0;
  uint32_t script = 0;
  if (!t.entry(index_, nullptr, &cur, nullptr)) cur = 0;
  if (!t.entry(index, &script, &next, nullptr)) return false;
  if (cur > next) return false;
  index_ = index;
  frames_ = frames;
  ptr_ = script;
  timer_ = 0;
  loops_ = 0;
  color_on = light_on = false;
  return true;
}

void ColAnim::start_script(uint32_t script) {
  index_ = 0;
  frames_ = 0;
  ptr_ = script;
  timer_ = 0;
  loops_ = 0;
  color_on = light_on = false;
}

bool ColAnim::step(const ColAnimTable& t, const Extra& extra, const Flash& flash) {
  const Archive* a = t.archive;
  if (!a) return false;
  auto word = [&](uint32_t at) { uint32_t w = 0; a->u32(at, &w); return w; };
  auto rgba = [](uint32_t w, uint8_t out[4]) { out[0] = (uint8_t)(w >> 24); out[1] = (uint8_t)(w >> 16); out[2] = (uint8_t)(w >> 8); out[3] = (uint8_t)w; };
  if (ptr_ && timer_ != 0) --timer_;
  for (int guard = 0; ptr_ && timer_ == 0 && guard < 512; ++guard) {
    const uint32_t w = word(ptr_);
    const int op = (int)(w >> 26);
    const uint32_t value = w & 0x3FFFFFFu;
    switch (op) {
      // ---- lbcommand.c's
      case 0: ptr_ = 0; break;                                    // Reset
      case 1: timer_ += (int32_t)value; ptr_ += 4; break;         // SynchronousTimer
      case 2: timer_ = (int32_t)value; ptr_ += 4; break;          // AsynchronousTimer
      case 3:                                                     // SetLoop
        if (loops_ + 2 > 8) { ptr_ = 0; break; }
        stack_[loops_++] = ptr_ + 4;
        stack_[loops_++] = value;
        ptr_ += 4;
        break;
      case 4:                                                     // ExecuteLoop
        if (loops_ < 2) { ptr_ += 4; break; }
        if (--stack_[loops_ - 1] != 0) { ptr_ = stack_[loops_ - 2]; break; }
        ptr_ += 4;
        loops_ -= 2;
        break;
      case 5: {                                                   // Subroutine
        uint32_t to = 0;
        if (loops_ >= 8 || !a->pointer(ptr_ + 4, &to)) { ptr_ = 0; break; }
        stack_[loops_++] = ptr_ + 8;
        ptr_ = to;
        break;
      }
      case 6:                                                     // Return
        if (loops_ < 1) { ptr_ = 0; break; }
        ptr_ = stack_[--loops_];
        break;
      case 7: {                                                   // Goto
        uint32_t to = 0;
        ptr_ = a->pointer(ptr_ + 4, &to) ? to : 0;
        break;
      }
      case 8: timer_ = INT32_MAX; ptr_ += 4; break;               // wait for good
      case 9:                                                     // the picture's flash
        if (flash) flash((int)((w >> 18) & 0xFF), (int)(w & 0x3FFFF));
        ptr_ += 4;
        break;
      // ---- lb_803BA248's
      case 0x0A: return true;                                     // the end
      case 0x0B: timer_ += (int32_t)value; ptr_ += 4; break;
      case 0x0C: color_on = light_on = false; ptr_ += 4; break;
      case 0x0D: {                                                // a light: on alpha, turned, its colour
        light_alpha = (w >> 25) & 1;
        int32_t x = (int32_t)((w >> 12) & 0xFFF), yz = (int32_t)(w & 0xFFF);
        if (x & 0x800) x -= 0x1000;
        if (yz & 0x800) yz -= 0x1000;
        light_rot_x = (float)x;
        light_rot_yz = (float)yz;
        rgba(word(ptr_ + 4), light);
        for (int k = 0; k < 4; ++k) { l_[k] = light[k]; lblend_[k] = 0; }
        ptr_ += 8;
        light_on = true;
        break;
      }
      case 0x0E:
        rgba(word(ptr_ + 4), light);
        for (int k = 0; k < 4; ++k) { l_[k] = light[k]; lblend_[k] = 0; }
        ptr_ += 8;
        break;
      case 0x0F: {
        uint8_t to[4];
        rgba(word(ptr_ + 4), to);
        const float f = value ? (float)value : 1.0f;
        for (int k = 0; k < 4; ++k) lblend_[k] = ((0.5f + (float)to[k]) - (float)light[k]) / f;
        ptr_ += 8;
        break;
      }
      case 0x10: {
        int32_t x = (int32_t)((w >> 13) & 0x1FFF), yz = (int32_t)(w & 0x1FFF);
        if (x & 0x1000) x -= 0x2000;
        if (yz & 0x1000) yz -= 0x2000;
        light_rot_x = (float)x;
        light_rot_yz = (float)yz;
        ptr_ += 4;
        break;
      }
      case 0x11: light_on = false; ptr_ += 4; break;
      case 0x12:                                                  // a colour
        color_on = true;
        rgba(word(ptr_ + 4), color);
        for (int k = 0; k < 4; ++k) { c_[k] = color[k]; cblend_[k] = 0; }
        ptr_ += 8;
        break;
      case 0x13: {                                                // toward a colour over frames
        uint8_t to[4];
        rgba(word(ptr_ + 4), to);
        const float f = value ? (float)value : 1.0f;
        for (int k = 0; k < 4; ++k) cblend_[k] = ((0.5f + (float)to[k]) - (float)color[k]) / f;
        ptr_ += 8;
        break;
      }
      case 0x14: color_on = false; ptr_ += 4; break;
      default: {                                                  // the owner's
        const int n = extra ? extra(op, ptr_) : 0;
        if (n <= 0) { ptr_ = 0; break; }
        ptr_ += 4u * (uint32_t)n;
        break;
      }
    }
  }
  auto u8of = [](float v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : (int)v); };
  if (color_on)
    for (int k = 0; k < 4; ++k) { c_[k] += cblend_[k]; color[k] = u8of(c_[k]); }
  if (light_on)
    for (int k = 0; k < 4; ++k) { l_[k] += lblend_[k]; light[k] = u8of(l_[k]); }
  if (frames_ != 0 && --frames_ == 0) return true;
  return false;
}

}  // namespace launcher
