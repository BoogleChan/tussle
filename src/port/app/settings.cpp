// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace app {
namespace {
struct ButtonName { uint16_t bit; const char* key; const char* label; };
constexpr ButtonName kButtonNames[] = {
    {kPadL, "L", "L"}, {kPadR, "R", "R"}, {kPadZ, "Z", "Z"}, {kPadA, "A", "A"}, {kPadB, "B", "B"},
    {kPadX, "X", "X"}, {kPadY, "Y", "Y"}, {kPadStart, "START", "Start"}, {kPadUp, "DUP", "Up"},
    {kPadDown, "DDOWN", "Down"}, {kPadLeft, "DLEFT", "Left"}, {kPadRight, "DRIGHT", "Right"},
};
}  // namespace

std::string menu_buttons_text(uint16_t mask) {
  std::string s;
  for (const auto& b : kButtonNames) if (mask & b.bit) s += (s.empty() ? "" : "+") + std::string(b.key);
  return s.empty() ? "OFF" : s;
}
std::string menu_buttons_label(uint16_t mask) {
  std::string s;
  for (const auto& b : kButtonNames) if (mask & b.bit) s += (s.empty() ? "" : "+") + std::string(b.label);
  return s.empty() ? "Off" : s;
}
uint16_t parse_menu_buttons(const std::string& text, uint16_t fallback) {
  std::string t;
  for (char c : text) if (c != ' ' && c != '\t' && c != '\r') t += (char)std::toupper((unsigned char)c);
  if (t == "OFF" || t == "NONE" || t == "0") return 0;
  uint16_t mask = 0;
  size_t start = 0;
  while (start <= t.size()) {
    const size_t plus = t.find('+', start);
    const std::string name = t.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
    for (const auto& b : kButtonNames) if (name == b.key) mask |= b.bit;
    if (plus == std::string::npos) break;
    start = plus + 1;
  }
  return mask ? mask : fallback;
}

namespace {

std::string trim(std::string s) {
  const auto not_space = [](unsigned char c) { return c != ' ' && c != '\t' && c != '\r' && c != '\n'; };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
  s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
  return s;
}
bool as_bool(const std::string& v) { return v == "1" || v == "true" || v == "on" || v == "yes"; }
int as_int(const std::string& v, int lo, int hi, int fallback) {
  char* end = nullptr;
  const long n = std::strtol(v.c_str(), &end, 10);
  if (v.empty() || !end || *end) return fallback;
  return (int)std::clamp<long>(n, lo, hi);
}
const char* aspect_name(gx::AspectMode a) {
  switch (a) {
    case gx::AspectMode::Native: return "73:60";
    case gx::AspectMode::Force4_3: return "4:3";
    case gx::AspectMode::Force16_9: return "16:9";
    case gx::AspectMode::Stretch: return "stretch";
    default: return "auto";
  }
}

}  // namespace

bool load_settings(const std::string& path, Settings& s) {
  std::ifstream in(std::filesystem::u8path(path));
  if (!in) return false;
  gx::RenderOptions& v = s.video;
  std::string line;
  int old_ai_ports = 0;          // the older AI settings: the ports and one model for all of them
  std::string old_ai_model;
  bool ai_models_read = false;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '#' || line[0] == ';') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
    if (key == "iso") s.iso = val;
    else if (key == "backend") v.api = val == "d3d11" ? gx::RenderApi::D3D11 : val == "d3d12" ? gx::RenderApi::D3D12 : gx::RenderApi::Vulkan;
    else if (key == "vsync") v.vsync = as_bool(val);
    else if (key == "fullscreen") v.fullscreen = as_bool(val);
    else if (key == "exclusive_fullscreen") v.exclusive_fullscreen = as_bool(val);
    else if (key == "window") {
      int w = 0, h = 0;
      if (std::sscanf(val.c_str(), "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) { v.window_w = w; v.window_h = h; }
    }
    else if (key == "scale") v.efb_scale = val == "auto" ? 0 : as_int(val, 0, 8, v.efb_scale);
    else if (key == "msaa") { const int n = as_int(val, 1, 8, 1); v.msaa = n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1; }
    else if (key == "ssaa") v.ssaa = as_int(val, 1, 4, v.ssaa);
    else if (key == "anisotropy") v.anisotropy = as_int(val, 1, 16, v.anisotropy);
    else if (key == "shaders") v.shader_mode = val == "original" ? 0 : val == "uber" ? 1 : 2;
    else if (key == "aspect") {
      v.aspect = val == "73:60" ? gx::AspectMode::Native : val == "4:3" ? gx::AspectMode::Force4_3
               : val == "16:9" ? gx::AspectMode::Force16_9 : val == "stretch" ? gx::AspectMode::Stretch : gx::AspectMode::Auto;
    }
    else if (key == "widescreen") v.widescreen = as_bool(val);
    else if (key == "beam_sim") v.beam_sim = as_bool(val);
    else if (key == "beam_gain") v.beam_gain_pct = as_int(val, 10, 100, v.beam_gain_pct);
    // "beam_gamma": the sRGB curve's exponent. (beam_screen_gamma, beam_curve, beam_pixel_us, beam_response_us: colour
    // settings of 2026-12-21 and 22, gone.)
    else if (key == "beam_gamma") { const double g = std::strtod(val.c_str(), nullptr); if (g >= 1.0 && g <= 5.0) v.beam_gamma = (float)g; }
    else if (key == "beam_lcd_protection") v.beam_lcd = as_bool(val);
    else if (key == "deflicker") v.deflicker = as_bool(val);
    else if (key == "beam_scan") v.beam_scan = val == "off" ? 0 : val == "up" ? 2 : val == "right" ? 3 : val == "left" ? 4 : 1;
    else if (key == "beam_pos") v.beam_pos_pct = as_int(val, 0, 99, v.beam_pos_pct);
    else if (key == "beam_rhythm") v.beam_timing = val == "stretch" ? 1 : 0;   // not "beam_timing", the name until 2026-12-23: it saved stretch, then the default
    else if (key == "beam_flip_us") v.beam_flip_us = as_int(val, -1000, 500, v.beam_flip_us);
    else if (key == "shader_cache") v.shader_cache = val;
    else if (key == "audio_mode") v.audio_mode = as_int(val, 0, 2, v.audio_mode);
    else if (key == "audio_buffer_ms") v.audio_buffer_ms = as_int(val, 5, 200, v.audio_buffer_ms);
    else if (key == "audio_device") v.audio_device = val;
    else if (key == "volume") s.volume = as_int(val, 0, 100, s.volume);
    else if (key == "auto_update") s.auto_update = as_bool(val);
    else if (key == "voices") s.voices = as_int(val, 0, 2, s.voices);
    else if (key == "css_style") s.css_style = as_int(val, 0, 1, s.css_style);
    else if (key == "css_pose") s.css_pose = as_int(val, 0, 4, s.css_pose);
    else if (key == "music") s.music = as_int(val, 0, 100, s.music);
    else if (key == "delay") s.delay = as_int(val, 1, 9, s.delay);
    else if (key == "chat") s.chat = val == "off" ? 2 : val == "direct" ? 1 : 0;
    else if (key == "spectator") s.spectator = as_bool(val);
    else if (key == "spectator_port") s.spectator_port = as_int(val, 1, 65535, s.spectator_port);
    else if (key == "input_suggestions") s.input_suggestions = as_bool(val);
    else if (key == "ping_display") s.ping_display = as_bool(val);
    else if (key == "variable_delay") s.variable_delay = as_bool(val);
    else if (key == "auto_delay") s.auto_delay = as_bool(val);
    else if (key == "early_inputs") s.early_inputs = as_bool(val);
    else if (key == "other_skins") s.other_skins = std::atoi(val.c_str()) != 0 ? 1 : 0;
    else if (key == "offline_delay") s.offline_delay = std::clamp(std::atoi(val.c_str()), 0, 9);
    else if (key == "display_pacing") s.display_pacing = std::clamp(std::atoi(val.c_str()), 0, 2);
    else if (key == "vrr_frame_delay") s.vrr_frame_delay = val == "1" || val == "on" || val == "true";
    else if (key == "reflex") s.reflex = std::clamp(std::atoi(val.c_str()), 0, 2);
    else if (key == "menu_buttons") s.menu_buttons = parse_menu_buttons(val, s.menu_buttons);
    else if (key == "clip_buttons") s.clip_buttons = parse_menu_buttons(val, s.clip_buttons);
    else if (key == "menu_buttons_on") s.menu_buttons_on = as_bool(val);
    else if (key == "clip_buttons_on") s.clip_buttons_on = as_bool(val);
    else if (key == "replay_audio") s.replay_audio = std::clamp(std::atoi(val.c_str()), 0, 2);
    else if (key == "ai_port") { const int p = as_int(val, 0, 4, 0); if (p) old_ai_ports |= 1 << (p - 1); }
    else if (key == "ai_ports") old_ai_ports = as_int(val, 0, 15, old_ai_ports);
    else if (key == "ai_model") old_ai_model = val;
    else if (key.size() == 9 && key.compare(0, 8, "ai_model") == 0 && key[8] >= '1' && key[8] <= '4') { s.ai_models[key[8] - '1'] = val; ai_models_read = true; }
    else if (key == "ai_name") { for (std::string& n : s.ai_names) n = val; }   // before each port had its own
    else if (key.size() == 8 && key.compare(0, 7, "ai_name") == 0 && key[7] >= '1' && key[7] <= '4') s.ai_names[key[7] - '1'] = val;
    else if (key == "rumble") s.rumble = as_bool(val);
    else if (key == "background_input") s.background_input = as_bool(val);
    else if (key == "pal_stock_icons") s.pal_stock_icons = as_bool(val);
    else if (key == "no_screen_shake") s.no_screen_shake = as_bool(val);
    else if (key == "lagless_fod") s.lagless_fod = as_bool(val);
    else if (key == "freeze_fd") s.freeze_fd = as_bool(val);
    else if (key == "center_2p_hud") s.center_2p_hud = as_bool(val);
    else if (key == "flash_red_lcancel") s.flash_red_lcancel = as_bool(val);
    else if (key == "friendly_indicators") s.friendly_indicators = as_bool(val);
    else if (key == "user_dir") s.user_dir = val;
    else if (key == "replay_dir") s.replay_dir = val;
    else if (key == "slippi_replays") s.slippi_replays = as_bool(val);
    else if (key == "timeline_simple") s.timeline_simple = as_bool(val);
    else if (key == "card_dir") s.card_dir = val;
    else if (key == "engine") s.engine = val == "native" ? "native" : "recomp";
    else if (key == "crt") s.crt.enabled = as_bool(val);
    else if (key == "crt_scan") s.crt.interlaced = val != "240p";
    else if (key == "crt_output") s.crt.output = val == "mister" ? "mister" : "emudriver";
    else if (key == "mister_host") s.crt.mister_host = val;
    else if (key == "mister_lz4") s.crt.mister_lz4 = as_bool(val);
    else if (key == "crt_display") s.crt.display = val.empty() ? "auto" : val;
    else if (key == "crt_monitor") s.crt.monitor = val.empty() ? "generic_15" : val;
    else if (key == "crt_super_width") s.crt.super_width = as_int(val, 0, 4096, s.crt.super_width);
    else if (key == "crt_h_size") s.crt.h_size = std::clamp(std::atof(val.c_str()), 0.5, 2.0);
    else if (key == "crt_h_shift") s.crt.h_shift = as_int(val, -200, 200, s.crt.h_shift);
    else if (key == "crt_v_shift") s.crt.v_shift = as_int(val, -50, 50, s.crt.v_shift);
    else if (key == "crt_top_overscan") s.crt.top_overscan = as_int(val, 0, 40, s.crt.top_overscan);
    else if (key == "crt_bottom_overscan") s.crt.bottom_overscan = as_int(val, 0, 40, s.crt.bottom_overscan);
    else if (key == "crt_flip_delay") s.crt.flip_delay = as_int(val, 0, 20, s.crt.flip_delay);
    else if (key == "crt_quantile") s.crt.quantile = std::clamp(std::atof(val.c_str()), 0.5, 1.0);
    else if (key == "crt_online_reserve") s.crt.online_reserve = as_int(val, 1, 8, s.crt.online_reserve);
    else if ((key.size() == 5 && key.compare(0, 4, "port") == 0 && key[4] >= '1' && key[4] <= '4') || key.compare(0, 5, "bind.") == 0) {
      bool replaced = false;
      for (auto& kv : s.controls) if (kv.first == key) { kv.second = val; replaced = true; }
      if (!replaced) s.controls.emplace_back(key, val);
    }
  }
  if (!ai_models_read)
    for (int i = 0; i < 4; ++i) if (old_ai_ports & (1 << i)) s.ai_models[i] = old_ai_model.empty() ? "*" : old_ai_model;
  return true;
}

bool save_settings(const std::string& path, const Settings& s) {
  const gx::RenderOptions& v = s.video;
  const std::filesystem::path target = std::filesystem::u8path(path), temp = std::filesystem::u8path(path + ".tmp");
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "iso=" << s.iso << "\n"
        << "backend=" << (v.api == gx::RenderApi::D3D11 ? "d3d11" : v.api == gx::RenderApi::D3D12 ? "d3d12" : "vulkan") << "\n"
        << "vsync=" << v.vsync << "\n"
        << "fullscreen=" << v.fullscreen << "\n"
        << "exclusive_fullscreen=" << v.exclusive_fullscreen << "\n"
        << "window=" << v.window_w << "x" << v.window_h << "\n"
        << "scale=" << (v.efb_scale ? std::to_string(v.efb_scale) : std::string("auto")) << "\n"
        << "msaa=" << v.msaa << "\n"
        << "ssaa=" << v.ssaa << "\n"
        << "anisotropy=" << v.anisotropy << "\n"
        << "shaders=" << (v.shader_mode == 0 ? "original" : v.shader_mode == 1 ? "uber" : "hybrid") << "\n"
        << "aspect=" << aspect_name(v.aspect) << "\n"
        << "widescreen=" << v.widescreen << "\n"
        << "beam_sim=" << v.beam_sim << "\n"
        << "beam_gain=" << v.beam_gain_pct << "\n"
        << "beam_gamma=" << v.beam_gamma << "\n"
        << "beam_lcd_protection=" << v.beam_lcd << "\n"
        << "deflicker=" << v.deflicker << "\n"
        << "beam_scan=" << (v.beam_scan == 0 ? "off" : v.beam_scan == 2 ? "up" : v.beam_scan == 3 ? "right" : v.beam_scan == 4 ? "left" : "down") << "\n"
        << "beam_pos=" << v.beam_pos_pct << "\n"
        << "beam_rhythm=" << (v.beam_timing == 1 ? "stretch" : "steady") << "\n"
        << "beam_flip_us=" << v.beam_flip_us << "\n"
        << "shader_cache=" << v.shader_cache << "\n"
        << "audio_mode=" << v.audio_mode << "\n"
        << "audio_buffer_ms=" << v.audio_buffer_ms << "\n"
        << "audio_device=" << v.audio_device << "\n"
        << "volume=" << s.volume << "\n"
        << "auto_update=" << s.auto_update << "\n"
        << "voices=" << s.voices << "\n"
        << "css_style=" << s.css_style << "\n"
        << "css_pose=" << s.css_pose << "\n"
        << "music=" << s.music << "\n"
        << "delay=" << s.delay << "\n"
        << "chat=" << (s.chat == 2 ? "off" : s.chat == 1 ? "direct" : "on") << "\n"
        << "spectator=" << s.spectator << "\n"
        << "spectator_port=" << s.spectator_port << "\n"
        << "input_suggestions=" << s.input_suggestions << "\n"
        << "ping_display=" << s.ping_display << "\n"
        << "variable_delay=" << s.variable_delay << "\n"
        << "auto_delay=" << s.auto_delay << "\n"
        << "early_inputs=" << s.early_inputs << "\n"
        << "other_skins=" << s.other_skins << "\n"
        << "offline_delay=" << s.offline_delay << "\n"
        << "display_pacing=" << s.display_pacing << "\n"
        << "vrr_frame_delay=" << (s.vrr_frame_delay ? 1 : 0) << "\n"
        << "reflex=" << s.reflex << "\n"
        << "menu_buttons=" << menu_buttons_text(s.menu_buttons) << "\n"
        << "clip_buttons=" << menu_buttons_text(s.clip_buttons) << "\n"
        << "menu_buttons_on=" << s.menu_buttons_on << "\n"
        << "clip_buttons_on=" << s.clip_buttons_on << "\n"
        << "replay_audio=" << s.replay_audio << "\n"
        << "ai_model1=" << s.ai_models[0] << "\n"
        << "ai_model2=" << s.ai_models[1] << "\n"
        << "ai_model3=" << s.ai_models[2] << "\n"
        << "ai_model4=" << s.ai_models[3] << "\n"
        << "ai_name1=" << s.ai_names[0] << "\n"
        << "ai_name2=" << s.ai_names[1] << "\n"
        << "ai_name3=" << s.ai_names[2] << "\n"
        << "ai_name4=" << s.ai_names[3] << "\n"
        << "rumble=" << s.rumble << "\n"
        << "background_input=" << s.background_input << "\n"
        << "pal_stock_icons=" << s.pal_stock_icons << "\n"
        << "no_screen_shake=" << s.no_screen_shake << "\n"
        << "lagless_fod=" << s.lagless_fod << "\n"
        << "freeze_fd=" << s.freeze_fd << "\n"
        << "center_2p_hud=" << s.center_2p_hud << "\n"
        << "flash_red_lcancel=" << s.flash_red_lcancel << "\n"
        << "friendly_indicators=" << s.friendly_indicators << "\n"
        << "user_dir=" << s.user_dir << "\n"
        << "replay_dir=" << s.replay_dir << "\n"
        << "slippi_replays=" << s.slippi_replays << "\n"
        << "timeline_simple=" << s.timeline_simple << "\n"
        << "card_dir=" << s.card_dir << "\n"
        << "engine=" << s.engine << "\n";
    const CrtSettings& c = s.crt;
    out << "crt=" << c.enabled << "\n"
        << "crt_scan=" << (c.interlaced ? "480i" : "240p") << "\n"
        << "crt_output=" << c.output << "\n"
        << "mister_host=" << c.mister_host << "\n"
        << "mister_lz4=" << c.mister_lz4 << "\n"
        << "crt_display=" << c.display << "\n"
        << "crt_monitor=" << c.monitor << "\n"
        << "crt_super_width=" << c.super_width << "\n"
        << "crt_h_size=" << c.h_size << "\n"
        << "crt_h_shift=" << c.h_shift << "\n"
        << "crt_v_shift=" << c.v_shift << "\n"
        << "crt_top_overscan=" << c.top_overscan << "\n"
        << "crt_bottom_overscan=" << c.bottom_overscan << "\n"
        << "crt_flip_delay=" << c.flip_delay << "\n"
        << "crt_quantile=" << c.quantile << "\n"
        << "crt_online_reserve=" << c.online_reserve << "\n";
    for (const auto& kv : s.controls) out << kv.first << "=" << kv.second << "\n";
    if (!out) return false;
  }
  std::error_code ec;
  std::filesystem::rename(temp, target, ec);
  return !ec;
}

}  // namespace app
