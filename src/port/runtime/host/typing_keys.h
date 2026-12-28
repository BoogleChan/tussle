// While a menu takes typed text the keyboard is a keyboard: no key of it is a controller's button (its layout, a box's
// too, maps nearly every letter). Header-only (tests/typing_keys_test.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace host {

class TypingKeys {
 public:
  // Called each frame by the menu that reads the keyboard. On runs out by itself (a menu that closed can't leave the
  // keyboard dead in the game).
  void typing(bool on, uint64_t now_ms) {
    if (on) { until_ = now_ms + kLastsMs; held_ = true; }
    else until_ = 0;
  }
  // Whether the keys stay out of the controller: while text is typed, and after it until every key is let go, so the
  // Return that ends a line isn't pressed on what is behind it too. any_down() is only asked then.
  template <class AnyDown> bool blocks(uint64_t now_ms, const AnyDown& any_down) {
    if (now_ms < until_) return true;
    if (held_ && !any_down()) held_ = false;
    return held_;
  }
  bool held() const { return held_; }

 private:
  static constexpr uint64_t kLastsMs = 250;
  uint64_t until_ = 0;
  bool held_ = false;
};

// The letter a key (vk 'A' to 'Z') types: Caps Lock makes capitals, Shift the other of the two.
inline char typed_letter(int vk, bool shift, bool caps) { return (char)(shift != caps ? vk : vk - 'A' + 'a'); }

}  // namespace host
