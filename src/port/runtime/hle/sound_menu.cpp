// The port's audio settings on Melee's own Options > Sound (sound_menu.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound_menu.h"

#include "audio.h"

namespace mu {
#include "mu_host.h"
}

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace sound_menu {
namespace {
static_assert(Volume == (int)mu::MU_SOUND_MASTER && Output == (int)mu::MU_SOUND_OUTPUT && Buffer == (int)mu::MU_SOUND_BUFFER &&
              Device == (int)mu::MU_SOUND_DEVICE && Replay == (int)mu::MU_SOUND_REPLAY && Voices == (int)mu::MU_SOUND_VOICES, "sound_menu.h has the same numbers");

struct Found {
  std::mutex m;
  bool ready = false;
  std::vector<host::AudioDevice> list;
};

Link g_link;
std::shared_ptr<Found> g_found;                // of this opening of the screen; a late thread keeps its own
std::vector<host::AudioDevice> g_devices;      // the game's thread's, once found
bool g_changed = false;

bool devices() {
  if (!g_devices.empty()) return true;
  if (!g_found) return false;
  std::lock_guard<std::mutex> lk(g_found->m);
  if (!g_found->ready) return false;
  g_devices = g_found->list;
  return true;
}

int device_now() {
  if (!devices()) return 0;
  const std::string id = g_link.device();
  for (size_t i = 0; i < g_devices.size(); ++i) if (g_devices[i].id == id) return (int)i;
  return 0;   // unplugged: Windows' default plays
}
}  // namespace

void link(Link l) { g_link = std::move(l); }

std::string font_name(const std::string& utf8, int number) {
  std::wstring w((size_t)std::max(0, MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0)), L'\0');
  if (!w.empty()) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), w.data(), (int)w.size());
  std::wstring plain((size_t)(w.empty() ? 0 : std::max(0, FoldStringW(MAP_COMPOSITE, w.c_str(), (int)w.size(), nullptr, 0))), L'\0');
  if (!plain.empty()) FoldStringW(MAP_COMPOSITE, w.c_str(), (int)w.size(), plain.data(), (int)plain.size());
  std::string out;
  int letters = 0;
  for (const wchar_t c : plain) {
    if ((c >= 0x300 && c < 0x370) || c == 0xAE || c == 0x2122 || c == 0xA9) continue;   // accents, (R), TM, (C)
    const bool letter = c < 128 && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
    letters += letter;
    if (letter || (c < 128 && c && std::strchr(" :./%-,'&+!?()#_", (int)c))) out += (char)c;
    else if (c == '[' || c == '{') out += '(';
    else if (c == ']' || c == '}') out += ')';
    else if (c == 0x2019) out += '\'';
    else if (c == 0x2013 || c == 0x2014) out += '-';
    else if (c == 0xDF) out += "ss";
    else if (c == 0xD8 || c == 0xF8) out += c == 0xD8 ? 'O' : 'o';
    else if (c == 0xC6 || c == 0xE6) out += c == 0xC6 ? "Ae" : "ae";
    else out += '?';
  }
  if (!letters) out = "Device " + std::to_string(number);
  if (out.size() >= mu::MU_SOUND_NAME) out.resize(mu::MU_SOUND_NAME - 1);
  return out;
}

int32_t call(int32_t op, int32_t a, int32_t b, void* io) {
  if (!g_link.get) return 0;
  switch (op) {
    case mu::MU_SOUND_OPEN: {
      g_devices.clear();
      g_found = std::make_shared<Found>();
      g_link.post([found = g_found] {
        std::vector<host::AudioDevice> list = host::audio_list_devices();
        list.insert(list.begin(), host::AudioDevice{"", "Windows Default"});
        std::lock_guard<std::mutex> lk(found->m);
        found->list = std::move(list);
        found->ready = true;
      });
      return 1;
    }
    case mu::MU_SOUND_GET:
      return a == mu::MU_SOUND_DEVICE ? device_now() : g_link.get(a);
    case mu::MU_SOUND_SET:
      if (a == mu::MU_SOUND_DEVICE) {
        if (!devices() || b < 0 || b >= (int)g_devices.size()) return 0;
        g_link.set_device(g_devices[(size_t)b].id);
      } else {
        g_link.set(a, b);
      }
      g_changed = true;
      return 1;
    case mu::MU_SOUND_DEVICES:
      return devices() ? (int32_t)g_devices.size() : 0;
    case mu::MU_SOUND_DEVICE_NAME: {
      if (!io || !devices() || a < 0 || a >= (int)g_devices.size()) return 0;
      const std::string name = font_name(g_devices[(size_t)a].name, a);
      std::memcpy(io, name.c_str(), name.size() + 1);
      return 1;
    }
    case mu::MU_SOUND_CLOSE:
      if (g_changed) g_link.save();
      g_changed = false;
      return 1;
    default:
      return 0;
  }
}

}  // namespace sound_menu
