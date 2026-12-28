// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include "launcher_host.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "audio.h"
#include "controls.h"
#include "input_devices.h"
#include "crt_mode.h"
#include "gx_backend.h"
#include "gx_core.h"
#include "highlights.h"
#include "host.h"
#include "jukebox.h"
#include "../../runtime/cosmetics_audio/library.h"
#include "../../runtime/cosmetics_audio/lists.h"   // the player's own Lobby list
#include "../../runtime/cosmetics_audio/stage_songs.h"
#include "../source/source_host.h"
#include "cosmetics_host.h"
#include "lobby_history.h"
#include "lobby_service.h"
#include "lobby_yg.h"
#include "yg_friends.h"
#include "lobby_profiles.h"
#include "menu_sounds.h"
#include "phillip_ai.h"
#include "phillip_models.h"
#include "preview_scene.h"
#include "replay_audio.h"
#include "replay_library.h"
#include "slippi_account.h"
#include "typing_keys.h"
#include "update_popup.h"
#include "updater.h"
#include "window.h"
#include "yg_log.h"
#include "yg_session.h"

namespace launcher {

namespace {
// GameCube pad bits (PADStatus.button).
constexpr uint16_t kLeft = 0x0001, kRight = 0x0002, kDown = 0x0004, kUp = 0x0008, kA = 0x0100, kB = 0x0200, kStart = 0x1000;

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}
std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

double seconds() {
  static const double freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (double)f.QuadPart; }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart / freq;
}

// A lobby screen takes text (Menu::wants_text, from the last frame): the keyboard's letters, Backspace and
// Return are typed instead of standing for buttons.
bool g_text_mode = false;

// The keyboard's typing since the last frame: letters, digits, space and a few marks ('\b' Backspace, '\n'
// Return), only while text is wanted; and Ctrl+V (any time). Read from the keys' edges, as the rest of the
// menu's keys are. Marks follow a US layout.
void read_typing(bool on, Buttons& b) {
  static bool down[256];
  auto key = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
  const bool shift = key(VK_SHIFT), ctrl = key(VK_CONTROL), caps = host::input_caps_lock();
  auto edge = [&](int vk) { const bool d = key(vk), was = down[vk]; down[vk] = d; return d && !was; };
  const bool v = edge('V');
  if (v && ctrl) b.paste = true;
  static const char kShifted[] = ")!@#$%^&*(";
  for (int vk = 'A'; vk <= 'Z'; ++vk)
    if ((vk == 'V' ? v : edge(vk)) && on && !ctrl) b.typed += host::typed_letter(vk, shift, caps);
  for (int vk = '0'; vk <= '9'; ++vk)
    if (edge(vk) && on && !ctrl) b.typed += shift ? kShifted[vk - '0'] : (char)vk;
  struct Mark { int vk; char plain, shifted; };
  static const Mark kMarks[] = {{VK_SPACE, ' ', ' '}, {VK_OEM_MINUS, '-', '_'}, {VK_OEM_PERIOD, '.', '>'}, {VK_OEM_COMMA, ',', '<'},
                                {VK_OEM_2, '/', '?'}, {VK_OEM_7, '\'', '"'}, {VK_OEM_1, ';', ':'}, {VK_OEM_PLUS, '=', '+'},
                                {VK_BACK, '\b', '\b'}, {VK_RETURN, '\n', '\n'}};
  for (const Mark& m : kMarks)
    if (edge(m.vk) && on && !ctrl) b.typed += shift ? m.shifted : m.plain;
}

// Everything plugged in drives the menu: any controller on any port, and the keyboard while the
// window is in front.
Buttons read_held(HWND hwnd) {
  Buttons b;
  host::PadState pads[4];
  host::input_typing(g_text_mode && GetForegroundWindow() == hwnd);
  host::input_poll(pads);   // as the game reads them (also keeps the Controls page's connection facts current)
  bool guest[4] = {};       // a lobby guest's controller: its own screens only (Buttons::ctrl), not the menu's
  for (int n = 2; n <= online::lobby::kGuestsMax + 1; ++n) {
    const int c = online::lobby::service::guest_controller(n);
    if (c >= 0 && c < 4) guest[c] = true;
  }
  for (int i = 0; i < 4; ++i) guest[i] |= ((g_lobby_home_guests >> i) & 1) != 0;   // and those waiting for a lobby
  for (int i = 0; i < 4; ++i) {
    const host::PadState& p = pads[i];
    if (p.err != 0) continue;
    b.ctrl_on |= (uint8_t)(1u << i);
    uint16_t bits = (uint16_t)(p.button & 0x1F7F);
    if (p.stick_y > 44) bits |= kUp;
    if (p.stick_y < -44) bits |= kDown;
    if (p.stick_x < -44) bits |= kLeft;
    if (p.stick_x > 44) bits |= kRight;
    b.ctrl[i] = bits;
    if (guest[i]) continue;
    b.up |= (p.button & kUp) || p.stick_y > 44;
    b.down |= (p.button & kDown) || p.stick_y < -44;
    b.left |= (p.button & kLeft) || p.stick_x < -44;
    b.right |= (p.button & kRight) || p.stick_x > 44;
    b.a |= (p.button & kA) != 0;
    b.b |= (p.button & kB) != 0;
    b.start |= (p.button & kStart) != 0;
    b.pad |= (uint16_t)(p.button & 0x1F7F);
    b.l |= (p.button & 0x0040) != 0;
    b.r |= (p.button & 0x0020) != 0;
    b.x |= (p.button & 0x0400) != 0;
    b.y |= (p.button & 0x0800) != 0;
    b.z |= (p.button & 0x0010) != 0;
    b.c_left |= p.sub_x < -44;
    b.c_right |= p.sub_x > 44;
    b.c_down |= p.sub_y < -44;
    b.c_up |= p.sub_y > 44;
    const auto lean = [](int v) { return std::abs(v) < 16 ? 0.0f : std::clamp((float)v / 80.0f, -1.0f, 1.0f); };
    if (p.sub_x || p.sub_y) for (int k = 0; k < 2; ++k) if (const float v = lean(k ? p.sub_y : p.sub_x); std::fabs(v) > std::fabs(b.stick_c[k])) b.stick_c[k] = v;
  }
  if (GetForegroundWindow() == hwnd) {
    auto key = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    // Typing: letters, Backspace and Return are text, not buttons; nor is the key that ended it, until it is let go.
    const bool text = g_text_mode || host::input_typing_held();
    b.up |= key(VK_UP); b.down |= key(VK_DOWN); b.left |= key(VK_LEFT); b.right |= key(VK_RIGHT);
    b.a |= !text && key(VK_RETURN);
    b.b |= key(VK_ESCAPE) || (!text && key(VK_BACK));
    b.start |= key(VK_F5);
    b.escape = key(VK_ESCAPE);
    b.l |= key(VK_PRIOR) || (!text && key('Q'));
    b.r |= key(VK_NEXT) || (!text && key('E'));
    b.x |= key(VK_TAB);
    b.y |= !text && key('Y');
    b.z |= !text && key('Z');
    b.c_left |= !text && key(VK_OEM_COMMA);
    b.c_right |= !text && key(VK_OEM_PERIOD);
    b.c_down |= !text && key(VK_OEM_4);
    b.c_up |= !text && key(VK_OEM_6);
    if (!text) {   // the C-stick's keys turn a model, Page Up and Page Down bring it nearer
      if (key(VK_OEM_COMMA) || key(VK_OEM_PERIOD)) b.stick_c[0] = key(VK_OEM_PERIOD) ? 1.0f : -1.0f;
      if (key(VK_OEM_4) || key(VK_OEM_6)) b.stick_c[1] = key(VK_OEM_6) ? 1.0f : -1.0f;
    }
    read_typing(g_text_mode, b);
  } else {
    read_typing(false, b);
  }
  return b;
}
}  // namespace

static bool disc_file(const char* name, std::vector<uint8_t>& out) {
  uint32_t offset = 0, size = 0;
  if (!host::disc_find_file(name, &offset, &size) || !size || size > (64u << 20)) return false;
  out.resize(size);
  return host::disc_read(offset, out.data(), size);
}
static bool dol_read(uint32_t address, void* dst, uint32_t size) { return host::dol_data_read(address, dst, size); }

void load_sounds() {
  SoundClip clips[kMenuSoundCount];
  const bool all = load_menu_sounds(disc_file, dol_read, clips);
  int found = 0;
  for (int k = 0; k < kMenuSoundCount; ++k)
    if (clips[k]) { host::audio_set_ui_clip(k + 1, std::move(clips[k].stereo), clips[k].rate, clips[k].gain); ++found; }
  host::log("launcher: %d of %d of Melee's menu sounds from the disc%s", found, (int)kMenuSoundCount, all ? "" : " (the rest are ticks)");
}

std::string pick_disc(void* hwnd, const std::string& current) {
  wchar_t file[MAX_PATH * 4] = {};
  std::wstring dir;
  if (!current.empty()) {
    const std::wstring w = widen(current);
    const size_t slash = w.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir = w.substr(0, slash);
    // The current disc already in the box: Enter (or Open) keeps it.
    if (w.size() < sizeof file / sizeof file[0]) std::copy(w.begin(), w.end(), file);
  }
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof ofn;
  ofn.hwndOwner = (HWND)hwnd;
  ofn.lpstrFilter = L"GameCube disc images (*.iso;*.gcm)\0*.iso;*.gcm\0All files\0*.*\0";
  ofn.lpstrFile = file;
  ofn.nMaxFile = (DWORD)(sizeof file / sizeof file[0]);
  ofn.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
  ofn.lpstrTitle = L"Choose your Super Smash Bros. Melee (NTSC 1.02) disc image";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) return {};
  return narrow(file);
}

void relaunch(const std::string& page) {
  // Options the launcher owns: the new settings.ini decides them now.
  static const std::set<std::wstring> with_value = {
      L"--iso", L"--backend", L"--window", L"--scale", L"--msaa", L"--ssaa", L"--anisotropy", L"--aspect", L"--shaders",
      L"--volume", L"--music", L"--online-delay", L"--chat", L"--launcher-page"};
  static const std::set<std::wstring> alone = {
      L"--fullscreen", L"--vsync", L"--no-vsync", L"--widescreen", L"--pal-stock-icons", L"--no-screen-shake",
      L"--lagless-fod", L"--play"};
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  wchar_t module[MAX_PATH * 4] = {};
  GetModuleFileNameW(nullptr, module, (DWORD)(sizeof module / sizeof module[0]));
  auto quote = [](const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring q = L"\"";
    for (size_t i = 0; i < a.size(); ++i) {
      size_t slashes = 0;
      while (i < a.size() && a[i] == L'\\') { ++slashes; ++i; }
      if (i == a.size()) { q.append(slashes * 2, L'\\'); break; }
      if (a[i] == L'"') { q.append(slashes * 2 + 1, L'\\'); q += L'"'; }
      else { q.append(slashes, L'\\'); q += a[i]; }
    }
    return q + L"\"";
  };
  std::wstring line = quote(module);
  for (int i = 1; argv && i < argc; ++i) {
    const std::wstring a = argv[i];
    if (with_value.count(a)) { ++i; continue; }
    if (alone.count(a)) continue;
    line += L" " + quote(a);
  }
  if (argv) LocalFree(argv);
  line += page == "play" ? L" --play" : L" --launcher-page " + quote(widen(page));
  host::log("launcher: restarting for the new settings (%s)", page.c_str());
  host::log_flush();
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buffer(line.begin(), line.end());
  buffer.push_back(L'\0');
  if (CreateProcessW(module, buffer.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  } else {
    host::log("launcher: could not start the game again (error %lu); start it yourself", GetLastError());
  }
  host::window_destroy();
  host::end_process(0);
}

namespace {
// Text on the clipboard (the YouGame sign-in code).
void copy_to_clipboard(void* hwnd, const std::string& text) {
  if (text.empty() || !OpenClipboard((HWND)hwnd)) return;
  EmptyClipboard();
  const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
  if (HGLOBAL mem = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, (size_t)n * sizeof(wchar_t)) : nullptr) {
    if (wchar_t* w = (wchar_t*)GlobalLock(mem)) {
      MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, w, n);
      GlobalUnlock(mem);
      if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
    } else {
      GlobalFree(mem);
    }
  }
  CloseClipboard();
}
// The clipboard's text (a lobby code), ASCII only.
std::string paste_from_clipboard(void* hwnd) {
  std::string out;
  if (!OpenClipboard((HWND)hwnd)) return out;
  if (HANDLE mem = GetClipboardData(CF_UNICODETEXT)) {
    if (const wchar_t* w = (const wchar_t*)GlobalLock(mem)) {
      for (size_t i = 0; w[i] && out.size() < 256; ++i)
        if (w[i] >= 32 && w[i] < 127) out += (char)w[i];
        else if (w[i] == L'\n' || w[i] == L'\t') out += ' ';
      GlobalUnlock(mem);
    }
  }
  CloseClipboard();
  return out;
}

// The lobby screen's song (Lobby settings' Lobby music): plays the disc file on Slippi's jukebox and keeps the song it
// replaced; "" puts that song back, unless the game started or stopped a song meanwhile (then the game's stands).
// Menu thread only.
namespace {
struct LobbyMusic {
  std::string playing;               // the lobby's song now playing; "" none
  bool had = false;                  // the song it replaced
  uint32_t had_offset = 0, had_size = 0;
  uint32_t generation = 0;           // the jukebox's count once the lobby's song started
  std::string waiting;               // a player's own song that is not on this PC yet (logged once)
  bool started = false;              // the lobby's song was started (false: the game's own went on, nothing to put back)
} g_lobby_music;
// This player's own songs by their files' hashes (lobby_own_songs fills it): where the lobby's song is on this PC.
std::mutex g_own_songs_mx;
std::map<std::string, std::string> g_own_songs;
// Cosmetics > Audio's songs for Lobby music's list: the value the lobby carries and the name.
std::vector<std::pair<std::string, std::string>> lobby_own_songs() {
  std::vector<std::pair<std::string, std::string>> out;
  std::map<std::string, std::string> paths;
  for (const cosmetics_audio::library::Song& s : cosmetics_audio::library::list()) {
    if (s.stale || s.bytes == 0 || s.bytes > 16u * 1024 * 1024) continue;   // (not written yet; larger than a song that travels)
    const std::string path = cosmetics_audio::library::hps_path(s.id);
    const std::string hash = online::lobby::service::file_hash(path);   // worked out once a file
    if (hash.empty()) continue;
    paths[hash] = path;
    out.push_back({"@" + hash + " " + s.name, s.name});
  }
  std::lock_guard<std::mutex> lock(g_own_songs_mx);
  g_own_songs.swap(paths);
  return out;
}
}  // namespace
void lobby_music(const std::string& asked) {
  LobbyMusic& m = g_lobby_music;
  // The game's music in a File sync lobby of another player's: its owner's Lobby list pick plays here too, as a
  // lobby's own song does (it is fetched the same way).
  std::string file = asked;
  if (asked == "*") { const std::string said = online::lobby::service::lobby_song_said(); if (said.size() == 64) file = "@" + said; }
  if (file == m.playing) return;
  namespace jb = slippi::jukebox;
  if (!m.playing.empty() && m.started && jb::song_generation() == m.generation) {   // put the game's song back
    if (m.had) jb::start_song(m.had_offset, m.had_size);
    else jb::stop();
  }
  m.playing.clear();
  m.started = false;
  if (file.empty()) return;
  if (file == "*") {   // the lobby's music is the game's: this player's own Lobby list (Cosmetics > Audio), rolled once a visit
    m.playing = file;
    const auto playable = [](const std::string& id) { cosmetics_audio::library::Song s; return cosmetics_audio::library::find(id, s) && !s.stale && s.bytes > 0; };
    const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(cosmetics_audio::lists::kLobby, false, playable);
    const std::string path = pick.games_choice || pick.song.empty() ? std::string() : cosmetics_audio::library::hps_path(pick.song);
    // (the lobby hears it too when this player owns a File sync lobby: lobby_service.h tell_lobby_pick)
    online::lobby::service::tell_lobby_pick(path.empty() ? std::string() : online::lobby::service::file_hash(path));
    if (path.empty()) return;   // the game's music goes on
    m.had = jb::current_song(&m.had_offset, &m.had_size);
    jb::start_file(path);
    m.started = true;
    m.generation = jb::song_generation();
    host::log("lobby music: one of the player's songs, from their Lobby list");
    return;
  }
  if (file.size() >= 65 && file[0] == '@') {   // a player's own song: "@" + its file's SHA-256 (+ " " + its name)
    const std::string hash = file.substr(1, 64);
    std::string path;
    {
      std::lock_guard<std::mutex> lock(g_own_songs_mx);
      const auto it = g_own_songs.find(hash);
      if (it != g_own_songs.end()) path = it->second;
    }
    if (path.empty()) path = online::lobby::service::file_path(hash);   // another player's, once File sync brought it
    if (path.empty() && m.waiting != file) {   // perhaps one of this player's own, not listed since the program started
      lobby_own_songs();
      std::lock_guard<std::mutex> lock(g_own_songs_mx);
      const auto it = g_own_songs.find(hash);
      if (it != g_own_songs.end()) path = it->second;
    }
    if (path.empty()) {   // not here (yet): asked again next frame; the game's own music meanwhile
      if (m.waiting != file) { m.waiting = file; host::log("lobby music: waiting for the lobby's own song (File sync brings it)"); }
      return;
    }
    m.waiting.clear();
    m.had = jb::current_song(&m.had_offset, &m.had_size);
    jb::start_file(path);
    m.playing = file;
    m.started = true;
    m.generation = jb::song_generation();
    host::log("lobby music: a player's own song%s", file.size() > 66 ? (", " + file.substr(66)).c_str() : "");
    return;
  }
  uint32_t offset = 0, size = 0;
  if (!host::disc_find_file(file, &offset, &size)) {   // by its name, as main.ssm is found
    host::log("lobby music: %s is not on the disc", file.c_str());
    m.playing = file;   // not looked for again every frame
    m.generation = jb::song_generation();
    m.had = jb::current_song(&m.had_offset, &m.had_size);
    return;
  }
  m.had = jb::current_song(&m.had_offset, &m.had_size);
  jb::start_song(offset, size);
  m.playing = file;
  m.started = true;
  m.generation = jb::song_generation();
  host::log("lobby music: %s", file.c_str());
}

// Cosmetics > Audio's Play: a song file of the player's on the same player, the game's song kept as the lobby's is.
// "" stops it and puts that song back, unless the game started or stopped a song meanwhile. Menu thread only.
namespace {
struct SongPreview {
  bool on = false, started = false, file = false;
  bool had = false;
  uint32_t had_offset = 0, had_size = 0;
  uint32_t generation = 0;
  std::chrono::steady_clock::time_point since;
} g_song_preview;
void song_preview(const std::string& path) {
  SongPreview& m = g_song_preview;
  namespace jb = slippi::jukebox;
  if (m.on && jb::song_generation() == m.generation) {
    if (path.empty()) { if (m.had) jb::start_song(m.had_offset, m.had_size); else jb::stop(); }
  } else if (!path.empty()) {
    m.had = jb::current_song(&m.had_offset, &m.had_size);   // (a second song in a row keeps the first one's)
  }
  m.on = false;
  if (path.empty()) return;
  jb::start_file(path);
  m.on = true;
  m.started = false; m.file = false;
  m.generation = jb::song_generation();
  m.since = std::chrono::steady_clock::now();
}
// The loop editor's: sound it keeps, from any frame, with a loop. The game's song is kept and put back the same way.
void song_preview_sound(std::shared_ptr<const std::vector<float>> stereo, size_t start, size_t end, size_t loop) {
  SongPreview& m = g_song_preview;
  namespace jb = slippi::jukebox;
  if (!(m.on && jb::song_generation() == m.generation)) m.had = jb::current_song(&m.had_offset, &m.had_size);
  jb::start_sound(std::move(stereo), start, end, loop);
  m.on = true;
  m.started = false; m.file = false;
  m.generation = jb::song_generation();
  m.since = std::chrono::steady_clock::now();
}
// One of the disc's songs by its number (a list's "Hear it" on the game's own song), kept and put back the same way.
void song_preview_game(int song) {
  SongPreview& m = g_song_preview;
  namespace jb = slippi::jukebox;
  const char* name = cosmetics_audio::game_song_file(song);
  uint32_t offset = 0, size = 0;
  if (!name || !host::disc_find_file(name, &offset, &size)) { host::log("audio: song %d is not on the disc", song); return; }
  if (!(m.on && jb::song_generation() == m.generation)) m.had = jb::current_song(&m.had_offset, &m.had_size);
  jb::replace_nothing();   // (the song itself, not what a list last put in its place)
  jb::start_song(offset, size);
  m.on = true;
  m.started = true; m.file = false;   // the disc's songs give no position: it plays until stopped
  m.generation = jb::song_generation();
  m.since = std::chrono::steady_clock::now();
}
// Seconds into it; -2 while it is being read, -1 once it is over (or the game started a song of its own).
double song_preview_position() {
  SongPreview& m = g_song_preview;
  if (!m.on || slippi::jukebox::song_generation() != m.generation) return -1.0;
  const double at = slippi::jukebox::file_position();
  if (at >= 0.0) { m.started = true; m.file = true; return at; }
  if (m.started) return m.file ? -1.0 : 0.0;   // (one of the disc's: no position, it plays on)
  return std::chrono::steady_clock::now() - m.since > std::chrono::seconds(8) ? -1.0 : -2.0;   // a file that never played
}
// Windows' open dialog for one song file. Empty when cancelled.
std::string pick_song(void* hwnd) {
  wchar_t file[MAX_PATH * 4] = {};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof ofn;
  ofn.hwndOwner = (HWND)hwnd;
  ofn.lpstrFilter = L"Songs (*.wav;*.mp3;*.ogg;*.flac;*.hps;*.brstm;*.bcstm;*.bfstm;*.nus3audio;*.lopus)\0*.wav;*.mp3;*.ogg;*.flac;*.hps;*.brstm;*.bcstm;*.bfstm;*.nus3audio;*.lopus\0All files\0*.*\0";
  ofn.lpstrFile = file;
  ofn.nMaxFile = (DWORD)(sizeof file / sizeof file[0]);
  ofn.lpstrTitle = L"Choose a song to add";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) return {};
  return narrow(file);
}
}  // namespace

PracticeStart g_practice_start;   // set_practice_start
std::function<void()> g_watch_start;   // set_watch_start
LabPart g_lab_part;               // set_lab_part

// The save's name tags, given by the game; and those made in a profile maker, until the game has saved them.
std::mutex g_tags_mx;
std::vector<std::string> g_tags, g_tags_new;

// The Join lobby page's data: the history kept on this PC, with what YouGame says of the player's friends and the lobbies
// they are in. Made again only when one of them changed.
std::shared_ptr<const LobbyHome> lobby_home(bool page) {
  namespace history = online::lobby::history;
  namespace friends = online::yg::friends;
  const online::yg::session::Snapshot sign_in = online::yg::session::snapshot();
  const std::string account = sign_in.state == online::yg::session::State::SignedIn ? sign_in.id : std::string();
  friends::want(account, page ? friends::kEveryMs : friends::kInLobbyMs, page);
  const std::shared_ptr<const friends::Snapshot> s = friends::snapshot();
  if (!s->up.empty()) history::set_listed();
  static std::shared_ptr<const LobbyHome> made;
  static std::shared_ptr<const friends::Snapshot> from;
  static std::string for_account;
  static uint64_t changes = 0;
  const uint64_t now_changes = history::changes();
  if (made && from == s && changes == now_changes && for_account == account) return made;
  from = s; changes = now_changes; for_account = account;
  const history::Store kept = history::all();
  auto h = std::make_shared<LobbyHome>();
  h->own_code = account.empty() ? std::string() : history::own_code(account);
  h->checked = s->lobbies_asked || account.empty();
  h->friends_known = s->known;
  h->message = s->message;
  h->said_ok = s->said_ok; h->said_accept = s->said_accept; h->said = s->said; h->said_to = s->said_to; h->said_n = s->said_n;
  auto up_of = [&](const std::string& code) -> const friends::Up* {
    const std::string room = online::lobby::yg::room_code(code);
    for (const friends::Up& u : s->up) if (u.room == room) return &u;
    return nullptr;
  };
  auto is_friend = [&](const std::string& user) {
    return std::any_of(s->list.begin(), s->list.end(), [&](const friends::Friend& f) { return f.link == friends::Link::Friends && history::same(f.username, user); });
  };
  const int64_t now = (int64_t)std::time(nullptr);
  for (const history::Past& p : kept.list) {
    LobbyHome::Past o;
    o.code = p.code; o.name = p.name; o.owner = p.owner; o.character = p.character; o.costume = p.costume;
    o.when = history::day(p.last, now);
    if (const friends::Up* u = up_of(p.code)) { o.up = 1; o.players = u->players; o.friends = (int)u->friends.size(); }
    else if (s->lobbies_known && kept.listed && is_friend(p.owner_user)) o.up = -1;   // YouGame would list a friend's lobby
    h->past.push_back(std::move(o));
  }
  std::stable_sort(h->past.begin(), h->past.end(), [](const LobbyHome::Past& a, const LobbyHome::Past& b) { return (a.up == 1) > (b.up == 1); });
  for (const friends::Friend& f : s->list) {
    if (f.link == friends::Link::Incoming && std::any_of(kept.declined.begin(), kept.declined.end(), [&](const std::string& d) { return history::same(d, f.username); })) continue;
    LobbyHome::Friend o;
    o.username = f.username; o.name = f.name; o.online = f.online;
    o.link = f.link == friends::Link::Incoming ? LobbyHome::Incoming : f.link == friends::Link::Requested ? LobbyHome::Requested : LobbyHome::Friends;
    for (const friends::Up& u : s->up)
      if (std::any_of(u.friends.begin(), u.friends.end(), [&](const std::string& q) { return history::same(q, f.username); })) {
        o.lobby = online::lobby::yg::typed_code(u.room.substr(5));
        for (const history::Past& p : kept.list) if (p.code == o.lobby) o.lobby_name = p.name;
      }
    for (const history::Past& p : kept.list)
      if (o.character < 0 && history::same(p.owner_user, f.username)) { o.character = p.character; o.costume = p.costume; }
    h->friends.push_back(std::move(o));
  }
  std::stable_sort(h->friends.begin(), h->friends.end(), [](const LobbyHome::Friend& a, const LobbyHome::Friend& b) { return !a.lobby.empty() > !b.lobby.empty(); });
  return made = std::move(h);
}

// The lobby's screens (lobby_screen.h) on the YouGame lobby (runtime/online/lobby_service.h).
LobbyAccess lobby_access(void* hwnd, const std::string& settings_path) {
  namespace svc = online::lobby::service;
  namespace prof = online::lobby::profiles;
  namespace yg = online::yg::session;
  LobbyAccess a;
  a.view = [] {
    const svc::Screen s = svc::screen();
    LobbyView v;
    v.state = (int)s.state;
    v.code = s.code;
    v.message = s.message;
    v.owner = s.owner;
    v.settings.name = s.settings.name;
    v.settings.max_players = s.settings.max_players;
    v.settings.rooms_by_owner = s.settings.rooms_by_owner;
    v.settings.rules_by_anyone = s.settings.rules_by_anyone;
    v.settings.chat = s.settings.chat;
    v.settings.music = s.settings.music;
    v.settings.file_sync = s.settings.file_sync;
    v.settings.tournament = s.tour != nullptr;
    auto seat = [](const svc::ScreenSeat& x) {
      LobbyView::Seat o;
      o.name = x.name; o.character = x.character; o.costume = x.costume; o.team = x.team; o.me = x.me;
      o.id = x.id; o.color = x.color; o.port = x.port; o.there = x.there; o.watching = x.watching;
      return o;
    };
    for (const svc::ScreenRoom& r : s.rooms) {
      LobbyView::Room o;
      o.id = r.id; o.name = r.name; o.phase = r.phase;
      o.mode = (int)r.rules.mode; o.stocks = r.rules.stocks; o.goals = online::lobby::goals_mode(r.rules.special) ? r.rules.goals : 0; o.hold = online::lobby::hold_mode(r.rules.special) ? r.rules.hold : 0; o.minutes = r.rules.time_minutes; o.ports = r.rules.ports;
      o.teams = r.rules.teams; o.players = r.players; o.open = r.open; o.mine = r.mine;
      o.port_kinds = r.ports;
      o.spectators = r.rules.spectators;
      for (const svc::ScreenSeat& x : r.playing) o.playing.push_back(seat(x));
      for (const svc::ScreenSeat& x : r.waiting) o.waiting.push_back(seat(x));
      for (const svc::ScreenSeat& x : r.seats) o.seats.push_back(seat(x));
      o.over = r.over;
      o.winners = r.winners;
      o.match = r.match;
      o.wins[0] = r.wins[0]; o.wins[1] = r.wins[1];
      v.rooms.push_back(std::move(o));
    }
    for (const svc::ScreenPlayer& p : s.players) {
      LobbyView::Player o;
      o.id = p.id; o.name = p.name; o.room = p.room; o.status = p.status; o.owner = p.owner; o.me = p.me; o.playing = p.playing;
      o.kick = p.kick;
      o.guest = p.guest;
      o.group = p.group;
      o.invited = p.invited;
      o.practice = p.practice;
      o.user = p.user;
      o.character = p.character; o.costume = p.costume;
      v.players.push_back(std::move(o));
    }
    for (const svc::GroupMember& m : s.group) {
      LobbyView::Member o;
      o.id = m.id; o.name = m.name; o.leader = m.leader; o.me = m.me; o.local = m.local; o.controller = m.controller;
      o.color = m.color; o.character = m.character; o.costume = m.costume; o.room = m.room;
      v.group.push_back(std::move(o));
    }
    v.group_leader = s.group_leader;
    for (const svc::GroupInvite& i : s.invites) v.invites.push_back({i.from, i.name, i.room, i.event, i.port, i.training});
    v.join.on = s.join.on;
    v.join.room = s.join.room;
    v.join.room_name = s.join.room_name;
    v.join.taken = s.join.taken;
    for (const svc::GroupJoinView::Pick& p : s.join.picks) v.join.picks.push_back({p.id, p.name, p.local, p.controller, p.port});
    v.my_room = s.my_room;
    for (const svc::ChatLine& l : s.chat) v.chat.push_back({l.name, l.text});
    v.refused = s.refused;
    v.refused_n = s.refused_n;
    v.signed_in = yg::snapshot().state == yg::State::SignedIn;
    if (s.tour) {   // made once per state
      static std::shared_ptr<const svc::TourView> from;
      static std::shared_ptr<const LobbyTour> made;
      if (from != s.tour) {
        const online::lobby::Tournament& t = s.tour->t;
        auto q = std::make_shared<LobbyTour>();
        q->set = t.set; q->rules_name = t.rules_name; q->list = t.list; q->calls = t.calls;
        q->started = t.started; q->serial = t.serial; q->b = s.tour->b;
        from = s.tour;
        made = std::move(q);
      }
      v.tour = made;
      v.tour_age = (int)((s.now - s.tour->at) / 1000);
    }
    return v;
  };
  static const auto rules_of = [](const NewRoomView& d) {
    svc::NewRoomRules r;
    r.name = d.name;
    r.special = d.special; r.mode = d.mode; r.stocks = d.stocks; r.goals = d.goals; r.hold = d.hold; r.minutes = d.minutes; r.teams = d.teams;
    r.ports = d.ports; r.stage_select = d.stage_select; r.set = d.set;
    r.handicap = d.handicap; r.damage_tenths = d.damage_tenths; r.random_stages = d.random_stages;
    r.skip_results = d.skip_results; r.ports_by = d.ports_by; r.rotation = d.rotation; r.rotation_wins = d.rotation_wins;
    r.first_strike = d.first_strike; r.spectators = d.spectators; r.joining = d.joining;
    r.set_ps_starter = d.set_ps_starter; r.runback = d.runback;
    return r;
  };
  static const auto tour_of = [](const LobbyTourChoice& c) { return svc::TourChoice{c.set, rules_of(c.rules), c.rules_name}; };
  static const auto mode_of = [](svc::Settings& st, const LobbySettingsView& s) {
    st.tournament = s.tournament;
    if (s.tournament && s.tour) st.tour = std::make_shared<const svc::TourChoice>(tour_of(*s.tour));
  };
  // A YouGame room holds 2, 4 or 6 players for now (MELEE_LOBBY_SEATS overrides, for tests).
  auto open = [](const std::string& what, const LobbySettingsView* s) -> std::string {
    const yg::Snapshot sign_in = yg::snapshot();
    if (sign_in.state != yg::State::SignedIn)
      return sign_in.state == yg::State::Checking ? "Checking the YouGame sign-in. Try again in a moment."
                                                  : "Sign in to YouGame first: Settings, Online, YouGame.";
    int seats = s ? (s->max_players <= 2 ? 2 : s->max_players <= 4 ? 4 : 6) : 6;
    if (const char* n = std::getenv("MELEE_LOBBY_SEATS")) seats = std::atoi(n);
    svc::Settings st;
    if (s) {
      st.name = s->name;
      st.max_players = s->max_players;
      st.rooms_by_owner = s->rooms_by_owner;
      st.rules_by_anyone = s->rules_by_anyone;
      st.chat = s->chat;
      st.music = s->music;
      st.file_sync = s->file_sync;
      mode_of(st, *s);
    }
    if (!svc::start(what, sign_in.name, seats, s ? &st : nullptr, online::lobby::history::own_code(sign_in.id)))
      return what == "create" ? "A lobby is open already." : "That is not a lobby code.";
    host::log("lobby screen: %s%s", what == "create" ? "create " : "join ", what == "create" ? s->name.c_str() : what.c_str());
    return {};
  };
  a.create = [open](const LobbySettingsView& s) { return open("create", &s); };
  a.join = [open](const std::string& code) { return open(code, nullptr); };
  a.home = lobby_home;
  a.friend_request = [](const std::string& username, bool accept) {
    if (!online::yg::friends::send(username, accept)) return false;
    if (accept) online::lobby::history::decline(username, false);
    return true;
  };
  a.friend_decline = [](const std::string& username) { online::lobby::history::decline(username, true); };
  a.tell_friend = [](const std::string& player) { svc::tell_friend(player); };
  a.forget_lobby = [](const std::string& code) { online::lobby::history::remove(code); };
  a.new_code = [] {
    const yg::Snapshot s = yg::snapshot();
    return s.state == yg::State::SignedIn ? online::lobby::history::new_own_code(s.id) : std::string();
  };
  a.leave = [] { svc::leave(); host::log("lobby screen: leave"); };
  a.create_room = [](int port, const NewRoomView& d) {
    svc::create_room(port, rules_of(d));
  };
  a.tour_settings = [](const LobbyTourChoice& c) { svc::tour_settings(tour_of(c)); };
  a.tour = [](const char* op) { svc::tour(op); host::log("lobby screen: %s", op); };
  a.tour_who = [](const char* op, const std::string& who) { svc::tour_who(op, who); };
  a.tour_enter = [](const std::string& who, bool on) { svc::tour_enter(who, on); };
  a.tour_move = [](const std::string& who, int to) { svc::tour_move(who, to); };
  a.tour_phillip = [](const std::string& who, const std::string& preset, int character, int costume, int how_many) { svc::tour_phillip(who, preset, character, costume, how_many); };
  a.tour_stand = [](int match, bool on, const std::string& as) { svc::tour_stand(match, on, as); };
  a.tour_result = [](int match, int side) { svc::tour_result(match, side); };
  a.tour_undo = [](int match) { svc::tour_undo(match); };
  a.join_room = [](int room, int port) { svc::join_room(room, port); };
  a.change_settings = [](const LobbySettingsView& s) {
    svc::Settings st;
    st.name = s.name; st.max_players = s.max_players; st.rooms_by_owner = s.rooms_by_owner;
    st.rules_by_anyone = s.rules_by_anyone; st.chat = s.chat; st.music = s.music; st.file_sync = s.file_sync;
    mode_of(st, s);
    svc::lobby_settings(st);
  };
  a.rename_room = [](const std::string& name) { svc::rename_room(name); host::log("lobby screen: room renamed"); };
  a.say = [](const std::string& text) { svc::say(text); };
  a.kick = [](const std::string& player) { svc::kick(player); host::log("lobby screen: kick asked"); };
  a.copy = [hwnd](const std::string& text) { copy_to_clipboard(hwnd, text); };
  a.paste = [hwnd] { return paste_from_clipboard(hwnd); };
  a.enter_watching = [] { if (g_watch_start) g_watch_start(); };
  a.enter_select = [] {
    svc::enter_select();
    gx::hold_picture(240, false);   // the lobby's screen stays until the room's select is made (h_lobby_screen)
    host::log("lobby screen: to the room's select");
  };
  // Solo practice: lobby_practice.json beside settings.ini, and the way into Training CE.
  a.load_practice = [settings_path] { return practice::load(settings_path); };
  a.save_practice = [settings_path](const practice::Settings& s) {
    if (!practice::save(settings_path, s)) host::log("lobby screen: could not write %s", practice::path_beside(settings_path).c_str());
  };
  if (g_practice_start)
    a.start_practice = [settings_path](int controller, const LobbyProfile* p) {
      const std::string why = g_practice_start(practice::load(settings_path), controller, p);
      if (why.empty()) gx::hold_picture(240, false);   // the faded page stays until Training CE's first frame (source_host.cpp h_practice)
      return why;
    };
  // The New room window's presets: lobby_presets.json beside settings.ini.
  a.load_presets = [settings_path] { return presets::load(settings_path); };
  a.save_presets = [settings_path](const presets::Store& s) {
    if (!presets::save(settings_path, s)) host::log("lobby screen: could not write %s", presets::path_beside(settings_path).c_str());
  };
  // Profiles: lobby_profiles.json beside settings.ini.
  a.profiles = [settings_path] {
    const prof::Store s = prof::load(settings_path);
    LobbyProfiles out;
    for (const prof::Profile& p : s.list) out.list.push_back({p.name, p.color, p.character, p.costume, p.rumble, p.tag, p.victory});
    for (int k = 0; k < 4; ++k) out.last[k] = s.last[k];
    return out;
  };
  a.save_profiles = [settings_path](const LobbyProfiles& in) {
    prof::Store s;
    for (const LobbyProfile& p : in.list) s.list.push_back({p.name, p.color, p.character, p.costume, p.rumble, p.tag, p.victory});
    for (int k = 0; k < 4; ++k) s.last[k] = in.last[k];
    if (!prof::save(settings_path, s)) host::log("lobby screen: could not write %s", prof::path_beside(settings_path).c_str());
  };
  auto card = [](const LobbyProfile& p) { return profile_card(p); };
  a.tags = [] {
    std::lock_guard<std::mutex> lock(g_tags_mx);
    std::vector<std::string> all = g_tags;
    for (const std::string& t : g_tags_new) if (std::find(all.begin(), all.end(), t) == all.end()) all.push_back(t);
    return all;
  };
  a.new_tag = [](const std::string& t) {
    std::lock_guard<std::mutex> lock(g_tags_mx);
    if (!t.empty() && std::find(g_tags_new.begin(), g_tags_new.end(), t) == g_tags_new.end()) g_tags_new.push_back(t);
  };
  a.set_card = [card](int local, const LobbyProfile& p) {
    svc::set_card(local, card(p));
    // Their victory song (the profile's): the lobby names it to the other games and offers the file (File sync).
    cosmetics_audio::library::Song song;
    std::string path, hash;
    if (!p.victory.empty() && cosmetics_audio::library::find(p.victory, song) && !song.stale && song.bytes > 0 && song.bytes <= 16u * 1024 * 1024) {
      path = cosmetics_audio::library::hps_path(p.victory);
      hash = path.empty() ? std::string() : svc::file_hash(path);
    }
    svc::set_victory_song(local, hash, path);
  };
  a.songs = [] {
    std::vector<std::pair<std::string, std::string>> out;
    for (const cosmetics_audio::library::Song& s : cosmetics_audio::library::list())
      if (!s.stale && s.bytes > 0 && s.bytes <= 16u * 1024 * 1024) out.push_back({s.id, s.name});   // (those that can travel)
    return out;
  };
  a.add_guest = [card](int controller, const LobbyProfile& p) {
    const int n = svc::add_guest(controller, card(p));
    host::log("lobby screen: guest %d on controller %d", n, controller + 1);
    return n;
  };
  a.remove_guest = [](int controller) { svc::remove_guest(controller); host::log("lobby screen: guest on controller %d removed", controller + 1); };
  // As long as Melee's Rumble screen's own (mnvibration.c: 14 frames). Off by itself: the page may close meanwhile.
  a.buzz = [](int controller) {
    std::thread([controller] {
      host::input_rumble(controller, true);
      std::this_thread::sleep_for(std::chrono::milliseconds(14 * 1000 / 60));
      host::input_rumble(controller, false);
    }).detach();
  };
  a.driver = [] { return svc::driver(); };
  a.invite = [](const std::string& player) { svc::invite(player); };
  a.answer_invite = [](const std::string& leader, bool yes, int room) { svc::answer_invite(leader, yes, room); };
  a.leave_group = [] { svc::leave_group(); };
  a.group_port = [](int local, int port) { svc::group_port(local, port); };
  a.group_cancel = [] { svc::group_cancel(); };
  a.music = [](const std::string& file) { lobby_music(file); };
  a.own_songs = lobby_own_songs;
  a.port_color = [](int port) {   // as the game's mu_player_color: in a room, free for all, a human's port
    const svc::View v = svc::view();
    if (!v.in_room || v.teams || port < 0 || port >= (int)v.port.size()) return -1;
    const svc::PortView& p = v.port[(size_t)port];
    return (p.kind == 1 || p.kind == 4) && p.color >= 0 && p.color <= 0xFFFFFF ? p.color : -1;
  };
  return a;
}

// A web page in the player's browser. Only https addresses (the YouGame approval page, checked by yg_session).
void open_in_browser(const std::string& url) {
  if (url.rfind("https://", 0) != 0) return;
  const int n = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
  if (n <= 0) return;
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, w.data(), n);
  ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// Slippi's replay folders that exist: the Slippi Launcher's settings name them, Documents\Slippi without it.
std::vector<std::string> slippi_replay_folders() {
  auto known = [](REFKNOWNFOLDERID id) {
    PWSTR w = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &w)) && w) s = w;
    CoTaskMemFree(w);
    return s;
  };
  std::string text;
  if (const std::wstring roaming = known(FOLDERID_RoamingAppData); !roaming.empty()) {
    std::ifstream f(std::filesystem::path(roaming) / L"Slippi Launcher" / L"Settings", std::ios::binary);
    text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  std::vector<std::string> out;
  std::error_code ec;
  for (const std::string& f : replay::slippi_folders(text, narrow(known(FOLDERID_Documents))))
    if (std::filesystem::is_directory(std::filesystem::u8path(f), ec)) out.push_back(f);
  return out;
}

const char* const kOwnReplays = "replays";   // the game's own folder, beside the program (host.h, replay_dir)

// What the menu reaches of the program, for the launcher and the in-game menu alike.
Environment make_environment(app::Settings& settings, const std::string& settings_path, void* hwnd, const char* version,
                             const std::string& crt_status) {
  Environment env;
  env.dol_read = dol_read;
  env.disc_file = disc_file;
  env.sound = [](int s) { host::audio_ui_sound(s + 1); };
  env.heard = [&settings](const ReplayHeard& now) { replay_audio::heard(now, settings.replay_audio, settings.voices != 1, disc_file, dol_read); };
  env.sound_length = replay_audio::length;
  // Cosmetics > Audio (audio_pages.inc). Native only for now (the user, 2026-12-22): the Recomp has no Audio page.
  if (settings.engine == "native") {
    env.audio.play = song_preview;
    env.nucleus = true;   // Cosmetics > SSBM Nucleus (cosmetics_host started its worker)
    env.audio.position = song_preview_position;
    env.audio.play_sound = song_preview_sound;
    env.audio.play_game = song_preview_game;
    env.audio.dropped = [] { return host::window_take_dropped(); };
    env.audio.disc_plain = cosmetics_host::disc_plain;
    env.audio.sfx_changed = cosmetics_host::sfx_apply;
    env.audio.pick = [hwnd, &settings](std::string* why) -> std::string {
      // Windows' file window cannot come up over a screen the game owns outright.
      app::CrtLive live;
      if (app::crt_live(&live)) { *why = "Not in CRT mode: put the file in the import folder."; return {}; }
      if (settings.video.fullscreen && settings.video.exclusive_fullscreen) { *why = "Not in exclusive fullscreen: put the file in the import folder."; return {}; }
      return pick_song(hwnd);
    };
  }
  // YouGame: Settings > Online > YouGame (runtime/online/yg_session.h). The sign-in is kept beside settings.ini.
  {
    namespace yg = online::yg::session;
    yougame_ready(settings_path);
    env.yougame.account_value = [] { return yg::account_value(yg::snapshot()); };
    env.yougame.account_describe = [] { return yg::account_description(yg::snapshot()); };
    env.yougame.sign_in_value = [] { return yg::sign_in_value(yg::snapshot()); };
    env.yougame.sign_in_describe = [] {
      const yg::Snapshot s = yg::snapshot();
      if (s.state == yg::State::SignedIn) return std::string("Already signed in. Sign out first to use another account.");
      return yg::sign_in_description(s);
    };
    env.yougame.signed_in = [] { return yg::snapshot().state == yg::State::SignedIn; };
    env.yougame.sign_in = [] {
      switch (yg::snapshot().state) {
        case yg::State::SignedOut: case yg::State::Error: yg::begin_sign_in(); break;
        case yg::State::GettingCode: case yg::State::ShowingCode: yg::cancel(); break;
        default: break;
      }
    };
    env.yougame.sign_out = [] { yg::sign_out(); };
    env.yougame.tick = [hwnd] { yougame_show_code(hwnd); };
  }
  env.changed = [&settings] {
    host::audio_set_volume(settings.volume);
    host::audio_want(settings.video.audio_mode, settings.video.audio_buffer_ms, settings.video.audio_device.c_str());
    settings.controls = app::store_controls();
  };
  // Replays: the folder the game records into.
  env.replays.folder = host::options.replay_dir;
  // The browser's Player filter lists this player's codes first: the Slippi account's connect code
  // (user.json, found as Slippi Online finds it). YouGame's code is to be added here too.
  env.replays.my_codes = [&settings]() -> std::vector<std::string> {
    const std::string dir = settings.user_dir.empty() ? std::string("runtime/slippi/User/Slippi") : settings.user_dir;
    std::vector<std::string> codes;
    if (const slippi::account::Profile profile = slippi::account::resolve(std::filesystem::u8path(dir)))
      if (std::string code = slippi::account::text(profile.data, "connectCode"); !code.empty()) codes.push_back(code);
    return codes;
  };
  env.replays.scan = [] { return replay::scan(host::options.replay_dir); };
  {
    // Read on a thread that keeps out of the game's way (the in-game menu opens over a running match).
    const auto library = std::make_shared<replay::Library>([] { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); });
    const std::filesystem::path indexes = std::filesystem::absolute(std::filesystem::u8path(settings_path)).parent_path() / "replay-index";
    env.replays.refresh = [&settings, library, indexes] {
      std::vector<replay::Folder> folders = {{host::options.replay_dir, ""}};
      if (settings.slippi_replays)
        for (const std::string& f : slippi_replay_folders()) {
          uint64_t h = 1469598103934665603ull;   // FNV-1a: an index file per folder, beside settings.ini
          for (char c : f) h = (h ^ (uint8_t)c) * 1099511628211ull;
          char name[32];
          std::snprintf(name, sizeof name, "%016llx.json", (unsigned long long)h);
          folders.push_back({f, (indexes / name).u8string()});
        }
      library->refresh(folders);
      library->wait_first(150);   // a list its indexes know is there as the page opens
    };
    env.replays.list = [library] { return library->list(); };
    env.replays.generation = [library] { return library->generation(); };
    env.replays.reading = [library](size_t* done, size_t* total) { return library->reading(done, total); };
  }
  env.replays.slippi_folders = slippi_replay_folders;
  env.replays.own_folder = [] { return std::string(kOwnReplays); };
  env.replays.drives = [] {
    std::vector<std::string> out;
    const DWORD bits = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
      const wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
      const UINT kind = (bits >> i & 1) ? GetDriveTypeW(root) : DRIVE_NO_ROOT_DIR;
      if (kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE || kind == DRIVE_REMOTE || kind == DRIVE_RAMDISK) out.push_back(narrow(root));
    }
    return out;
  };
  env.replays.set_folder = [&settings](const std::string& path, std::string* why) {
    // A file is made there and taken away again: a folder that can't be written would lose the next matches.
    const std::filesystem::path dir = std::filesystem::u8path(path.empty() ? std::string(kOwnReplays) : path);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::wstring probe = (dir / L".replay-folder-test").wstring();
    const HANDLE f = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
      *why = "The game can't write in this folder. Choose another one.";
      return false;
    }
    CloseHandle(f);
    settings.replay_dir = path;
    host::options.replay_dir = path.empty() ? std::string(kOwnReplays) : path;
    host::log("launcher: the replay folder is now %s", host::options.replay_dir.c_str());
    return true;
  };
  env.replays.stats = [](const std::string& path, replay::Stats& out) { return replay::compute_stats(path, out); };
  env.replays.save_clip = [](const std::string& path, int32_t start, int32_t end, std::string* why) -> std::string {
    std::error_code ec;
    const std::filesystem::path source = std::filesystem::u8path(path);
    // Beside the replay; a clip of one of Slippi's goes into our own replay folder (theirs is only read).
    const std::filesystem::path ours = std::filesystem::absolute(std::filesystem::u8path(host::options.replay_dir), ec).lexically_normal();
    const std::filesystem::path within = std::filesystem::absolute(source, ec).lexically_normal().lexically_relative(ours);
    const bool slippi = within.empty() || *within.begin() == "..";
    const std::filesystem::path folder = (slippi ? ours : source.parent_path()) / "Clips";
    std::filesystem::create_directories(folder, ec);
    char tag[32];
    const int32_t at = std::max<int32_t>(0, start - replay::kFirstFrame) / 60;
    std::snprintf(tag, sizeof tag, "_clip_%02d-%02d", at / 60, at % 60);
    std::filesystem::path dest = folder / (source.stem().u8string() + tag + ".slp");
    for (int n = 2; std::filesystem::exists(dest, ec) && n < 100; ++n)
      dest = folder / (source.stem().u8string() + tag + "_" + std::to_string(n) + ".slp");
    const std::string out = dest.u8string();
    return replay::write_clip(path, start, end, out, why) ? out : std::string();
  };
  if (g_lab_part)
    env.replays.lab = [](const std::string& path, int32_t start, int32_t end, int you, bool still, bool now, std::string* why) {
      *why = g_lab_part(path, start, end, you, still, now);
      return why->empty();
    };
  // The logging player: melee_port_playback.exe beside this program plays the replay in its own
  // window and writes the game's state every frame (runtime/hle/state_log.h) into
  // StateLogs\<replay name>\ beside settings.ini, with its log and the replay as it recorded it again.
  env.replays.play_logged = [&settings, settings_path](const std::string& path, std::string* message) -> bool {
    namespace fs = std::filesystem;
    std::error_code ec;
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    const fs::path exe = fs::path(module).parent_path() / L"melee_port_playback.exe";
    if (!fs::is_regular_file(exe, ec)) {
      *message = "The logging player is not built yet: run build_playback.bat in the project folder.";
      return false;
    }
    const fs::path replay = fs::absolute(fs::u8path(path), ec);
    const fs::path base = fs::absolute(fs::u8path(settings_path), ec).parent_path();
    const fs::path out = base / L"StateLogs" / replay.stem();
    fs::create_directories(out, ec);
    if (ec) { *message = "Could not make the folder " + out.u8string() + "."; return false; }
    auto quote = [](const std::wstring& a) { return L"\"" + a + L"\""; };
    std::wstring line = quote(exe.wstring()) + L" --replay " + quote(replay.wstring()) + L" --replay-dir " + quote(out.wstring()) +
                        L" --state-log " + quote((out / (replay.stem().wstring() + L".mlstate")).wstring()) +
                        L" --log-file " + quote((out / L"playback.log").wstring()) +
                        L" --settings-path " + quote(fs::absolute(fs::u8path(settings_path), ec).wstring());
    if (!settings.iso.empty()) line += L" --iso " + quote(fs::absolute(fs::u8path(settings.iso), ec).wstring());
    // The player needs no controller: it leaves the GameCube adapter to this program.
    SetEnvironmentVariableW(L"MELEE_NO_GC_ADAPTER", L"1");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buffer(line.begin(), line.end());
    buffer.push_back(L'\0');
    const bool started = CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != 0;
    const DWORD error = started ? 0 : GetLastError();
    SetEnvironmentVariableW(L"MELEE_NO_GC_ADAPTER", nullptr);
    if (!started) {
      host::log("launcher: could not start the logging player (error %lu)", error);
      *message = "Could not start the logging player (Windows error " + std::to_string(error) + ").";
      return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    host::log("launcher: logging player started for %s; state log in %s", path.c_str(), out.u8string().c_str());
    *message = "Playing in the logging player. Its state log goes to StateLogs\\" + replay.stem().u8string() + ".";
    return true;
  };
  // The Codes page lists the code set the game was compiled with: the build copies it into Sys beside the game.
  env.code_ini = [] {
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::wstring path(module);
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"Sys\\GameSettings\\GALE01r2.ini";
    std::string text;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
      char buf[65536];
      size_t n;
      while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
      std::fclose(f);
    }
    return text;
  };
  // portraits.ini beside settings.ini (the working folder): written with every character when missing.
  env.portraits_ini = [] {
    std::string text;
    if (FILE* f = std::fopen("portraits.ini", "rb")) {
      char buf[16384];
      size_t n;
      while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
      std::fclose(f);
      if (text.find(".left]") != std::string::npos) return text;
      // An older file (one section per character, both sides): the new layout first, the old
      // settings after it, so they still count (later sections win).
      text = portraits_ini_template() + "\r\n; Your settings from before (each sets both sides):\r\n" + text;
      if (FILE* o = std::fopen("portraits.ini", "wb")) { std::fwrite(text.data(), 1, text.size(), o); std::fclose(o); }
      return text;
    }
    text = portraits_ini_template();
    if (FILE* f = std::fopen("portraits.ini", "wb")) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
    return text;
  };
  {
    // The AI pages, on Phillip's model list (runtime/hle/phillip_models.h).
    AiAccess& ai = env.ai;
    ai.models = [] {
      std::vector<AiModel> out;
      for (const phillip_models::Model& m : phillip_models::models()) {
        if (!m.pro.empty()) continue;   // only its preset plays it
        AiModel a;
        a.name = m.name;
        a.label = phillip_models::label(m);
        for (size_t i = 0; i < m.characters.size(); ++i) a.plays += (i ? " or " : "") + phillip_models::character_name(m.characters[i]);
        for (size_t i = 0; i < m.opponents.size(); ++i) a.against += (i ? (i + 1 == m.opponents.size() ? " or " : ", ") : "") + phillip_models::character_name(m.opponents[i]);
        if (a.against.empty()) a.against = "any character";
        a.kind = m.agent_type;
        // "fox_d18_vs_marth_v6.2" -> "v6.2"
        const size_t v = m.name.rfind("_v");
        a.version = v != std::string::npos && v + 2 < m.name.size() && std::isdigit((unsigned char)m.name[v + 2]) ? m.name.substr(v + 1) : "-";
        a.delay = m.delay;
        a.mb = (double)m.size / 1e6;
        a.present = m.present;
        a.download = m.download;
        a.progress = m.progress;
        a.error = m.error;
        out.push_back(std::move(a));
      }
      return out;
    };
    for (const phillip_models::Preset& p : phillip_models::presets()) {
      using Preset = phillip_models::Preset;
      AiPreset a;
      a.id = p.id;
      a.name = p.name;
      if (p.kind == Preset::Pro) a.fighter = phillip_models::character_name(p.fighter);
      a.text = p.kind == Preset::Auto ? std::string("Phillip's strongest AI for each match: it changes with who is being fought.")
             : p.kind == Preset::Level ? "One AI for every opponent, as strong as a " + a.name + " player. Plays 18 fighters. 196 MB."
             : p.kind == Preset::Basic ? std::string("Learned from human matches only. Much weaker than Auto.")
             : a.fighter + " played like " + a.name + ", with AIs from Melee Unlocked and Phillip.";
      ai.presets.push_back(std::move(a));
    }
    ai.generation = [] { return phillip_models::generation(); };
    ai.refresh = [] { phillip_models::refresh(); };
    ai.refresh_state = [] { return phillip_models::refresh_state(); };
    ai.refresh_error = [] { return phillip_models::refresh_error(); };
    ai.index_date = [] { return phillip_models::index_date(); };
    ai.download = [](const std::string& n) { phillip_models::download(n); };
    ai.cancel = [](const std::string& n) { phillip_models::cancel(n); };
    ai.remove = [](const std::string& n) { return phillip_models::remove(n); };
    ai.names = [](const std::string& n) { return phillip_models::info(n).names; };
    ai.runtime_problem = [] { return phillip_ai::runtime_available() ? std::string() : phillip_ai::runtime_status(); };
    ai.folder = phillip_models::folder();
    for (char& c : ai.folder) if (c == '/') c = '\\';
  }
  {
    // The Controls page, on the input system's own tables (app/controls.h).
    ControlsAccess& ca = env.controls;
    const std::vector<host::PortSource> choices = app::port_choices();
    for (const host::PortSource& s : choices) ca.sources.push_back(app::source_name(s));
    ca.source = [choices](int port) {
      const host::PortSource& now = host::g_port_sources[(size_t)port];
      for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i].kind == now.kind && (now.kind == host::DeviceKind::None || now.kind == host::DeviceKind::Keyboard || choices[i].index == now.index))
          return (int)i;
      return 0;
    };
    // Only what is plugged in can take a port: past the others, the way the player turned the row.
    ca.set_source = [choices](int port, int i) {
      const host::PortSource now = host::g_port_sources[(size_t)port];
      int from = 0;
      for (size_t k = 0; k < choices.size(); ++k) if (choices[k] == now) from = (int)k;
      const int way = i < from ? -1 : 1;
      for (; i >= 0 && i < (int)choices.size(); i += way)
        if (choices[(size_t)i].kind == host::DeviceKind::None || app::source_connected(choices[(size_t)i])) {
          app::set_port_source(port, choices[(size_t)i]);
          return;
        }
    };
    ca.connected = [](int port) { return app::source_connected(host::g_port_sources[(size_t)port]); };
    ca.actions = [](int port) { return app::bindable_actions(host::g_port_sources[(size_t)port].kind); };
    ca.action_label = [](int action) { return std::string(app::action_name(action)); };
    ca.binding = [](int port, int action) {
      const host::PortSource& s = host::g_port_sources[(size_t)port];
      return app::input_name(s.kind, app::binding_get(s, action));
    };
    ca.reset = [&settings](int port) {
      const host::PortSource& s = host::g_port_sources[(size_t)port];
      app::bindings_reset(s);
      settings.controls = app::store_controls();
    };
    // The controller it listens to, whichever port it has by the time it is pressed.
    auto listening = std::make_shared<host::PortSource>();
    ca.capture_begin = [listening](int port) {
      *listening = host::g_port_sources[(size_t)port];
      host::input_begin_capture(*listening);
    };
    ca.capture_poll = [listening](int, int action) {
      uint32_t input = 0;
      const int got = host::input_poll_capture(input);
      if (got <= 0) return got;
      return app::binding_place(*listening, action, input).done ? 1 : -1;
    };
    ca.capture_cancel = [] { host::input_cancel_capture(); };
  }
  for (const host::AudioDevice& d : host::audio_list_devices()) env.audio_devices.emplace_back(d.id, d.name);
  env.pick_disc = [hwnd, &settings] { return pick_disc(hwnd, settings.iso); };
  env.save = [&settings, &settings_path] {
    if (!app::save_settings(settings_path, settings)) host::log("launcher: could not write %s", settings_path.c_str());
  };
  env.d3d11_available = gx::d3d11_available();
  env.d3d12_available = gx::d3d12_available();
  env.vanilla_disc = host::disc_has_vanilla_dol();
  env.version = std::string("slippi-crt-recomp ") + version;
  env.crt_status = crt_status;
  env.crt_available = app::crt_available();
  if (env.crt_available) {
    // The tear test on frame delay as it runs (app/crt_mode.h).
    env.tear.info = [](TearInfo& t) {
      app::CrtLive l;
      if (!app::crt_live(&l)) return false;
      t.active_lines = l.active_lines;
      t.top_hidden = l.top_hidden; t.bottom_hidden = l.bottom_hidden; t.flip_wait = l.flip_wait;
      t.start_line = l.start_line; t.window_start_line = l.window_start_line; t.deadline_line = l.deadline_line;
      t.last_tear_line = l.last_tear_line;
      t.frames = l.frames; t.late = l.late; t.visible_tears = l.visible_tears;
      t.budget_ms = l.budget_ms; t.mean_wait_ms = l.mean_wait_ms;
      return true;
    };
    env.tear.apply = [&settings] { app::crt_tune(settings.crt); };
    env.tear.reset = [] { app::crt_reset_stats(); };
    env.find_misters = [] { return app::crt_find_misters(); };
    env.tear.work = [](double ms) {
      const double end = seconds() + ms / 1000.0;
      while (seconds() < end) YieldProcessor();
    };
  }
  return env;
}

// How long the menu's frames take. The replay preview shows the replay frame for the time a frame
// starts, so a frame that takes longer than a refresh shows up as a skipped replay frame. Logs each
// such frame (up to 30 each time the menu opens) with where its time went, and a count every 600
// frames and when the menu closes.
struct MenuFrameTimes {
  static constexpr int kLogged = 30;
  uint32_t frames = 0, late = 0, logged = 0;
  double worst = 0.0, prev_start = 0.0;
  void add(double start, double wait, double update, double draw, double send) {
    const double period_ms = 1000.0 / 60.0;
    const double work = (wait + update + draw + send) * 1000.0;
    const double interval = prev_start > 0.0 ? (start - prev_start) * 1000.0 : 0.0;
    prev_start = start;
    ++frames;
    worst = std::max(worst, std::max(work, interval));
    if (work > period_ms || interval > period_ms + 2.0) {
      ++late;
      if (logged++ < kLogged)
        host::log("menu frame %u: %.1f ms since the last one, its work %.1f ms (waiting for the GX thread %.1f, "
                  "update %.1f, draw %.1f, hand-over %.1f)", frames, interval, work, wait * 1000.0, update * 1000.0,
                  draw * 1000.0, send * 1000.0);
    }
    if (frames % 600 == 0) summary();
  }
  void summary() {
    if (!frames) return;
    host::log("menu: %u frames, %u over a refresh, worst %.1f ms", frames, late, worst);
    worst = 0.0;
  }
};

// "UPDATING" over the launcher's pages (run); none over the game: nothing is downloaded there.
UpdatePopup* g_update_popup = nullptr;
bool updating() {
  static const bool show = std::getenv("MELEE_SHOW_UPDATING") != nullptr;   // to look at it without a release
  return show || online::update::status().state == online::update::State::Downloading;
}

// Runs the menu until it has an outcome: the frame loop of both the launcher and the in-game menu.
Outcome menu_loop(Menu& menu, Canvas& canvas, HWND hwnd, std::string* page) {
  host::window_take_escape();   // an Esc from before the menu does not count
  ButtonRepeat repeat;
  // The first frame sees every button as already held: a button held while the menu opened (the A
  // that started the program from a front end, the menu buttons in the game) is not a press.
  repeat.update(read_held(hwnd), 0.0);
  const double period = 1.0 / 60.0;
  double last = seconds(), next = last + period;
  MenuFrameTimes times;
  struct Summary { MenuFrameTimes& t; ~Summary() { t.summary(); } } summary{times};
  for (;;) {
    // The GX thread (gx_core.h) reads the guest memory the last frame's commands point at (models,
    // textures, display lists) while it decodes and draws them. Wait for it before this frame can
    // free or load any of that (a replay highlighted, a page opened), as the game does at each
    // retrace. Without it the menu ran ahead of the frames presented, with no limit, and a replay's
    // models loaded over memory queued frames still drew from ("display list outside RAM").
    const double wait_from = seconds();
    gx::sync();
    const double synced = seconds();
    // CRT mode: each frame starts where frame delay puts it on the beam, and reads input right after.
    host::FramePacer* pacer = host::frame_pacer();
    if (pacer) pacer->begin_frame();
    host::window_pump();
    host::audio_poll();   // another output chosen here or in Windows
    if (host::window_closed()) return Outcome::Quit;
    // Alt+Enter is the renderer's (its frame start, Vulkan and Direct3D 11/12): it changes the window and
    // the swapchain together. Changing only the window here left exclusive fullscreen's swapchain on a
    // window that was no longer fullscreen: a black picture, also after Alt+Enter again.
    const double now = seconds();
    const double dt = std::clamp(now - last, 0.0, 0.1);
    last = now;
    Buttons held = read_held(hwnd);
    if (host::window_take_escape()) held.b = true;
    const double update_from = seconds();
    const Outcome o = menu.update(repeat.update(held, dt), dt);
    g_text_mode = o == Outcome::None && menu.wants_text();
    if (o != Outcome::None) {
      if (page) *page = menu.page_name();
      return o;
    }
    const double draw_from = seconds();
    canvas.begin_frame();
    menu.draw(canvas);
    if (g_update_popup) g_update_popup->draw(canvas, updating(), now);
    replay_audio::drawn();
    const double drawn = seconds();
    gx::release_picture();   // a picture held while the game changed screens (the lobby's): this frame shows
    canvas.end_frame(Color(0, 0, 0));
    const double sent = seconds();
    times.add(wait_from, synced - wait_from, draw_from - update_from, drawn - draw_from, sent - drawn);
    if (pacer) continue;
    // 60 frames a second: V-Sync waits in the present; without it, wait here.
    double t = seconds();
    if (t < next) {
      const double ms = (next - t) * 1000.0;
      if (ms > 2.0) Sleep((DWORD)(ms - 1.5));
      while (seconds() < next) YieldProcessor();
      next += period;
    } else {
      next = t + period;
    }
  }
}
}  // namespace

void yougame_ready(const std::string& settings_path) {
  online::yg::log::set([](const std::string& line) { host::log("%s", line.c_str()); });   // the game's log
  online::yg::session::init(settings_path);
}
void yougame_show_code(void* hwnd) {
  namespace yg = online::yg::session;
  static uint64_t handled = 0;
  const yg::Snapshot s = yg::snapshot();
  if (s.state != yg::State::ShowingCode || s.code_seq == 0 || s.code_seq == handled) return;
  handled = s.code_seq;
  copy_to_clipboard(hwnd, s.user_code);
  open_in_browser(yg::approval_link(s));
}

Result run(app::Settings& settings, const std::string& settings_path, void* hwnd, const std::string& start_page,
           const char* version, const std::string& crt_status) {
  Result result;
  Environment env = make_environment(settings, settings_path, hwnd, version, crt_status);
  Canvas canvas;
  UpdatePopup popup;   // before the menu: the pages hand back only what was loaded after them
  if (settings.auto_update && !popup.load(canvas, env.disc_file)) host::log("launcher: no window for updates (NtAppro could not be read)");
  Menu menu(settings, env);
  if (!menu.load(canvas)) {
    host::log("launcher: the disc's font could not be read; starting the game");
    return result;
  }
  host::log("launcher: Melee's font and %d of %d menu pieces from the disc (%u KB)", menu.art().loaded, menu.art().wanted,
            canvas.memory_used() / 1024);
  menu.open_page(start_page.empty() ? "main" : start_page);
  g_update_popup = &popup;
  result.outcome = menu_loop(menu, canvas, (HWND)hwnd, &result.page);
  g_update_popup = nullptr;
  replay_audio::end();
  host::log("launcher: %s", result.outcome == Outcome::Play ? "play" : result.outcome == Outcome::Quit ? "quit" : "restart");
  return result;
}

// The windows over the game (below) keep models in the memory this menu takes.
void notice_join();
void highlights_join();
void clips_join();
namespace {
uint32_t g_live_opens = 0;   // the in-game menu opened: its canvas takes the memory the windows' models were in
}

Outcome run_in_game(app::Settings& settings, const std::string& settings_path, void* hwnd, const char* version,
                    const std::string& crt_status, std::function<bool()> should_close, const std::string& page) {
  // The game's drawing state, put back before it draws again. Not between two halves of a command.
  const std::shared_ptr<gx::SavedState> gx_state = gx::save_state();
  if (!gx_state) return Outcome::None;
  Environment env = make_environment(settings, settings_path, hwnd, version, crt_status);
  env.in_game = true;
  env.pick_disc = nullptr;
  env.lobby = lobby_access(hwnd, settings_path);   // the game's Online > Lobby opens its "lobby" page
  env.should_close = std::move(should_close);
  if (settings.engine == "native") env.try_select = [](int style) { source_port::try_select(style); };   // Cosmetics > Character select
  Outcome outcome = Outcome::Play;
  // The menu's drawing takes the memory the windows over the game keep their models in: they load them again after.
  notice_join();
  highlights_join();
  clips_join();
  ++g_live_opens;
  {
    Canvas canvas;   // borrows the game's memory and gives it back when it goes
    Menu menu(settings, env);
    if (menu.load(canvas)) {
      host::log("menu: opened in the game%s", page.empty() || page == "main" ? "" : (" on its \"" + page + "\" page").c_str());
      menu.open_page(page.empty() ? "main" : page);
      // (Back from the select tried out: B goes on to Cosmetics, as before it.)
      if (!page.empty() && page != "main") menu.set_close_page(page == "cosmetics_select" ? "cosmetics" : page);
      outcome = menu_loop(menu, canvas, (HWND)hwnd, nullptr);
    } else {
      host::log("menu: the disc's font could not be read");
    }
    gx::sync();   // the menu's last frame drawn before its textures leave the game's memory
  }
  gx::restore_state(*gx_state);
  lobby_music("");   // the lobby page's song, if it was playing: the game's back
  replay_audio::end();   // (and a replay's)
  if (outcome == Outcome::Restart) outcome = Outcome::Play;   // the in-game menu never restarts the program
  host::log("menu: %s", outcome == Outcome::Quit ? "quit" : "back to the game");
  return outcome;
}

// ---- the launcher over the running game -----------------------------------------------------------
namespace {
// Where the game's display copies go while it is on its way into a preview scene: never sampled, so
// the preview window keeps the picture it had through the loading frames.
const uint32_t& kHiddenPicture = Canvas::kHiddenPicture;

struct Live {
  LiveOptions options;
  std::unique_ptr<Canvas> canvas;
  std::unique_ptr<Menu> menu;
  ButtonRepeat repeat;
  double last = 0;
};
std::unique_ptr<Live> g_live;

void close_live() {
  replay_audio::end();
  gx::set_display_capture(0, 0);
  host::set_game_pad_filter(nullptr);
  host::audio_set_muted(false);
  preview::end();                    // a preview scene goes back to the main menu
  host::input_take_menu_request();   // the menu's own presses do not reopen it
  host::input_hold_until_release();  // nor does the A or Start that closed it reach the game
  g_live.reset();
}
}  // namespace


bool live_open(const LiveOptions& options, const std::string& page) {
  if (g_live) return true;
  notice_join();   // (the practice window's too)
  highlights_join();   // (and the results screen's)
  clips_join();        // (and the event menu's)
  ++g_live_opens;
  auto live = std::make_unique<Live>();
  live->options = options;
  LiveOptions& o = live->options;   // the environment's functions refer to these: they live as long as the menu
  Environment env = make_environment(*o.settings, o.settings_path, o.hwnd, o.version, o.crt_status);
  env.live = true;
  {
    std::function<void()> changed = env.changed;
    env.changed = [changed, &o] {
      if (changed) changed();
      if (o.apply) o.apply();
    };
  }
  env.preview_scene = [](const std::string& scene) { preview::request(scene); };
  live->canvas = std::make_unique<Canvas>();
  live->menu = std::make_unique<Menu>(*o.settings, env);
  if (!live->menu->load(*live->canvas)) {
    host::log("launcher: the disc's font could not be read");
    return false;
  }
  live->menu->open_page(page.empty() ? "main" : page);
  host::window_take_escape();   // an Esc from before the menu does not count
  // The first frame sees every button as already held: the menu buttons, or the A that started the
  // program from a front end, are not a press.
  live->repeat.update(read_held((HWND)o.hwnd), 0.0);
  live->last = seconds();
  gx::set_display_capture(Canvas::kGamePicture, Canvas::kXfb);
  host::audio_set_muted(true);
  // The game sees its controllers plugged in and nothing held.
  host::set_game_pad_filter([](host::PadState pads[4]) {
    for (int i = 0; i < 4; ++i) {
      const int8_t err = pads[i].err;
      pads[i] = host::PadState{};
      pads[i].err = err;
    }
  });
  host::log("launcher: over the game (%u KB)", live->canvas->memory_used() / 1024);
  g_live = std::move(live);
  return true;
}

bool live_is_open() { return g_live != nullptr; }

// ---- over the game's frame: the settings and window of what follows ------------------------------------------
namespace {
const LiveOptions* g_corner_options = nullptr;
}  // namespace

void corner_options(const LiveOptions& options) { g_corner_options = &options; }

// ---- solo practice: the notice over the game ------------------------------------------------------------------
namespace {
struct NoticeView {
  std::unique_ptr<Canvas> canvas;   // the in-game menu's memory, as the corner's
  std::unique_ptr<Menu> menu;       // only its lobby parts are used
  uint32_t opens = 0;
  bool ok = false;
  bool live = false;                // it has a game of the room's match (practice_live_reset)
  bool ready = false;               // whose picture can be drawn this frame
  bool spectate = false;            // it is the spectate window's too (spectate_open)
  bool over_select = false;         // over the room's select, not the lobby's page
  bool room = false, room_ok = false;   // solo practice's: with the room between its matches (Menu::room_load)
};
std::unique_ptr<NoticeView> g_notice;

void notice_load(NoticeView& n) {
  const double from = seconds();
  if (n.menu) n.menu->live_join();
  gx::sync();   // the frames the GX thread may still draw read the old pictures' memory
  n.live = n.ready = false;
  n.menu.reset();
  n.canvas.reset();
  const LiveOptions& o = *g_corner_options;
  Environment env = make_environment(*o.settings, o.settings_path, o.hwnd, o.version, o.crt_status);
  env.in_game = true;
  env.lobby = lobby_access(o.hwnd, o.settings_path);
  // The room's match in the window: its players' colours and their own skins, by the match's own ports.
  env.lobby.port_color = [](int port) {
    const online::lobby::service::View v = online::lobby::service::view();
    if (!v.in_room || v.teams || port < 0 || port >= (int)v.recorded.size()) return -1;
    const int color = v.recorded[(size_t)port].color;
    return color >= 0 && color <= 0xFFFFFF ? color : -1;
  };
  env.room_look = cosmetics_host::room_look;
  env.room_portrait = cosmetics_host::room_portrait;
  n.canvas = std::make_unique<Canvas>();
  n.menu = std::make_unique<Menu>(*o.settings, env);
  n.ok = n.spectate ? n.menu->spectate_load(*n.canvas, n.over_select) : n.menu->notice_load(*n.canvas);
  n.room_ok = n.ok && !n.spectate && n.room && n.menu->room_load(*n.canvas);
  n.opens = g_live_opens;
  host::log("practice: the notice's pictures %s (%.0f ms, %u KB)", n.ok ? "loaded" : "are not on the disc", (seconds() - from) * 1000.0,
            n.canvas->memory_used() / 1024);
}
}  // namespace

void set_lab_part(LabPart lab) { g_lab_part = std::move(lab); }
void set_practice_start(PracticeStart start) { g_practice_start = std::move(start); }
practice::Settings practice_settings() { return g_corner_options ? practice::load(g_corner_options->settings_path) : practice::Settings(); }
void practice_save(const practice::Settings& s) {
  if (g_corner_options && !practice::save(g_corner_options->settings_path, s)) host::log("practice: its settings could not be written");
}
// A profile's costume as it is put on: an added one whose skin is out of use or gone (or on the Recomp, which has none) is
// neutral. The profile keeps its number: the skin may come back.
static int worn_costume(int character, int costume) {
  if (character < 0 || character > 25) return 0;
  const int n = online::lobby::costumes_of(character);
  if (costume < n) return std::max(0, costume);
  const bool native = g_corner_options && g_corner_options->settings && g_corner_options->settings->engine == "native";
  return native && costume - n < online::lobby::kAddedCostumes && (cosmetics::match::slots(character, {}) >> (costume - n) & 1) ? costume : 0;
}
bool practice_profile(int controller, LobbyProfile& out) {
  if (!g_corner_options || controller < 0 || controller > 3) return false;
  const online::lobby::profiles::Store s = online::lobby::profiles::load(g_corner_options->settings_path);
  const int i = s.last[controller];
  if (i < 0 || i >= (int)s.list.size()) return false;
  const online::lobby::profiles::Profile& p = s.list[(size_t)i];
  out = {p.name, p.color, p.character, worn_costume(p.character, p.costume), p.rumble, p.tag};
  return true;
}
void practice_taken(uint16_t out[2]) {
  const app::Settings* s = g_corner_options ? g_corner_options->settings : nullptr;
  out[0] = s ? s->menu_mask() : 0;
  out[1] = s ? s->clip_mask() : 0;
}
void notice_open(bool room) {
  if (!g_corner_options || !g_corner_options->settings || g_live) return;
  if (!g_notice) g_notice = std::make_unique<NoticeView>();
  g_notice->spectate = false;
  g_notice->room = room;
  notice_load(*g_notice);
}
ButtonRepeat g_spectate_repeat;
uint16_t g_spectate_pad = 0xFFFF;
double g_spectate_read = 0;
void set_watch_start(std::function<void()> start) { g_watch_start = std::move(start); }
void spectate_return() { Menu::lobby_return_ = true; }
void spectate_sound(int kind) { host::audio_ui_sound(kind + 1); }
bool spectate_open(bool over_select) {
  if (!g_corner_options || !g_corner_options->settings || g_live) return false;
  if (!g_notice) g_notice = std::make_unique<NoticeView>();
  g_notice->spectate = true;
  g_notice->over_select = over_select;
  notice_load(*g_notice);
  g_spectate_repeat = ButtonRepeat();
  g_spectate_repeat.update(read_held((HWND)g_corner_options->hwnd), 0.0);   // what is held (the Y) isn't pressed
  g_spectate_pad = 0xFFFF;
  g_spectate_read = seconds();
  host::window_take_escape();
  return g_notice->ok;
}
void spectate_new_match() {
  if (g_notice && g_notice->spectate && g_notice->ok) g_notice->menu->spectate_forget();
}
SpectateInput spectate_input() {
  SpectateInput in;
  if (!g_corner_options) return in;
  const double now = seconds();
  Buttons held = read_held((HWND)g_corner_options->hwnd);
  if (host::window_take_escape()) held.b = true;
  const Buttons b = g_spectate_repeat.update(held, std::clamp(now - g_spectate_read, 0.0, 0.1));
  g_spectate_read = now;
  in.held = held.pad;
  spectate::Keys& k = in.keys;
  k.left = b.left; k.right = b.right; k.a = b.a; k.b = b.b; k.x = b.x; k.y = b.y;
  k.clip = (held.pad & kDown & ~g_spectate_pad) != 0;   // the D-pad's down
  g_spectate_pad = held.pad;
  k.mouse = host::window_pointer(gx::g_picture_aspect.load(std::memory_order_relaxed), &k.mx, &k.my, &k.down);
  return in;
}
void spectate_draw(const SpectateFrame& f) {
  if (!g_notice || g_live || !g_notice->spectate) return;
  NoticeView& v = *g_notice;
  if (v.opens != g_live_opens) notice_load(v);   // the in-game menu was open: it took the pictures' memory
  if (!v.ok) return;
  gx::overlay_begin();
  Canvas& c = *v.canvas;
  c.begin_frame();
  if (f.seen != INT32_MIN) v.menu->spectate_see(c, f.seen);
  else if (f.behind) v.menu->spectate_behind(c);
  else v.menu->spectate_clear(c);
  for (int i = 0; i < f.steps; ++i) v.menu->spectate_tick(*v.canvas, *f.room);
  v.menu->spectate_draw(c, *f.show, *f.room, *f.deaths, practice::buttons_name(f.buttons));
  if (f.notice->slide() > 0) v.menu->window_draw(c, *f.notice, f.hold, practice::buttons_name(f.buttons), false);
  v.menu->spectate_black(c, f.show->black());
  gx::release_picture();   // (the lobby's page, held while the select was entered)
  if (f.own) c.end_frame(Color(0, 0, 0)); else c.end_overlay();
  gx::overlay_end();
}
void notice_join() {
  if (g_notice && g_notice->menu) g_notice->menu->live_join();
}
bool practice_live_lost() {
  if (!g_notice || g_live) return false;
  if (g_notice->opens != g_live_opens) notice_load(*g_notice);   // the launcher was open over the game: it took the pictures' memory
  return !g_notice->live;
}
void practice_live_reset(const std::string& match, uint32_t game) {
  if (!g_notice || g_live || !g_notice->ok) return;
  NoticeView& v = *g_notice;
  v.menu->live_join();
  gx::sync();   // (once a game) the frame the GX thread may still draw read the old models' memory
  v.menu->live_reset(*v.canvas);
  v.live = true;
  v.ready = false;
  (void)match;   // (an id: never in a log)
  host::log("practice: the window takes game %u of the room's match", game);
}
void practice_live_feed(const uint8_t* bytes, size_t size) {
  if (g_notice && g_notice->live && size) g_notice->menu->live_feed(bytes, size);
}
bool practice_live_step() {
  if (!g_notice || g_live || !g_notice->live) return false;
  NoticeView& v = *g_notice;
  const bool was = v.ready;
  const double from = seconds();
  v.ready = v.menu->live_step(*v.canvas);
  if (v.ready && !was) host::log("practice: the room's match is in the window (its first frame took %.1f ms)", (seconds() - from) * 1000.0);
  return v.ready;
}
const replay::Summary* practice_live_summary(bool* over) {
  if (!g_notice || !g_notice->live) return nullptr;
  *over = g_notice->menu->live_ended();
  return g_notice->menu->live_summary();
}
void notice_draw(const practice::Window& w, float hold, uint16_t buttons, const spectate::Room* room, int steps) {
  if (!g_notice || g_live) return;
  NoticeView& v = *g_notice;
  if (v.opens != g_live_opens) notice_load(v);
  if (!v.ok || w.slide() <= 0) return;
  gx::overlay_begin();
  v.canvas->begin_frame();
  if (!v.room_ok) room = nullptr;
  if (room && w.match < practice::Window::kFade) for (int i = 0; i < std::min(steps, 6); ++i) v.menu->spectate_tick(*v.canvas, *room);
  v.menu->window_draw(*v.canvas, w, hold, practice::buttons_name(buttons), v.ready, room);
  v.canvas->end_overlay();
  gx::overlay_end();
}
online::lobby::service::Card profile_card(const LobbyProfile& p) {
  online::lobby::service::Card c;
  c.color = p.color; c.character = p.character; c.costume = worn_costume(p.character, p.costume); c.name = p.name; c.rumble = p.rumble; c.tag = p.tag;
  return c;
}
void name_tags_set(std::vector<std::string> tags) {
  std::lock_guard<std::mutex> lock(g_tags_mx);
  g_tags = std::move(tags);
}
bool name_tag_take(std::string& tag) {
  std::lock_guard<std::mutex> lock(g_tags_mx);
  while (!g_tags_new.empty()) {
    tag = g_tags_new.front();
    g_tags_new.erase(g_tags_new.begin());
    if (std::find(g_tags.begin(), g_tags.end(), tag) != g_tags.end()) continue;
    g_tags.push_back(tag);   // (the game's next list has it, or not when the save was full)
    return true;
  }
  return false;
}
// ---- over the room's character select ----
void select_open() {
  notice_open();
  if (!g_notice || !g_notice->ok) return;
  g_notice->menu->select_load(*g_notice->canvas);
}
void select_keep() {
  if (g_live || (g_notice && !g_notice->spectate && g_notice->opens == g_live_opens)) return;
  select_open();
}
bool profile_open(int controller, int local) {
  if (!g_notice || g_live || !g_notice->ok || g_notice->spectate || !g_corner_options) return false;
  g_notice->menu->profile_open(controller, local);
  return g_notice->menu->profile_ctrl_ >= 0;
}
bool profile_step() {
  if (!g_notice || g_live || !g_corner_options || g_notice->menu->profile_ctrl_ < 0) { g_text_mode = false; return false; }
  Menu& m = *g_notice->menu;
  Buttons held = read_held((HWND)g_corner_options->hwnd);
  const bool open = m.profile_tick(held);
  g_text_mode = open && m.profile_types();
  return open;
}
void profile_close() {
  g_text_mode = false;
  if (g_notice && g_notice->menu) g_notice->menu->profile_close();
}
void select_draw(const std::string& a, const std::string& b, int open) {
  if (!g_notice || g_live || !g_notice->ok || g_notice->spectate) return;
  NoticeView& v = *g_notice;
  if (v.menu->profile_ctrl_ < 0 && v.menu->profile_dark_ > 0) --v.menu->profile_dark_;
  if (v.menu->profile_dark_ <= 0 && open <= 0) return;
  gx::overlay_begin();
  v.canvas->begin_frame();
  if (open > 0) v.menu->queue_draw(*v.canvas, a, b, open);
  v.menu->profile_draw(*v.canvas);
  v.canvas->end_overlay();
  gx::overlay_end();
}
void notice_sync(int open, int t) {
  if (!g_notice || g_live || open <= 0) return;
  NoticeView& v = *g_notice;
  if (v.opens != g_live_opens) notice_load(v);
  if (!v.ok) return;
  gx::overlay_begin();
  v.canvas->begin_frame();
  v.menu->sync_draw(*v.canvas, open, t);
  v.canvas->end_overlay();
  gx::overlay_end();
}
void notice_link(const LinkWindow& w) {
  if (!g_notice || g_live || w.open <= 0) return;
  NoticeView& v = *g_notice;
  if (v.opens != g_live_opens) notice_load(v);
  if (!v.ok) return;
  v.menu->link_load(*v.canvas);
  gx::overlay_begin();
  v.canvas->begin_frame();
  v.menu->link_draw(*v.canvas, w);
  v.canvas->end_overlay();
  gx::overlay_end();
}
void notice_close() {
  if (!g_notice) return;
  notice_join();
  gx::sync();
  g_notice.reset();
}

// ---- the results screen's highlights ----
namespace {
struct HighlightsView {
  std::unique_ptr<Canvas> canvas;   // the in-game menu's memory, as the corner's
  std::unique_ptr<Menu> menu;       // only its replay preview is used
  std::function<std::vector<uint8_t>()> stream;
  std::vector<Highlight> list;      // the loading thread's until `state` says it is done
  replay::Stats stats;              // ... and until `counted` does
  std::atomic<int> counted{0};      // 0 not yet, 1 there, -1 none
  HighlightReel reel;
  uint32_t opens = 0;
  std::atomic<int> state{0};        // 0 none, 1 loading, 2 loaded (the reel not made yet), 3 ready
  enum Busy { Idle, Seek, Page };   // what the thread does once they are loaded: a far frame made ready, the replay page's art
  Busy busy = Idle;
  std::atomic<bool> done{false};
  int32_t at = 0, seek_to = 0;      // the frame the models are ready for, and are being made ready for
  std::vector<int32_t> clips;
  std::string start_at;
  ButtonRepeat repeat;
  int tab = 0;
  float timeline = 0, page = 0;
  bool show_reel = false;
  bool drawn = false, keep = false, kept = false;   // the timeline's picture was drawn; is kept as it is drawn now; is in `held`
  int page_state = 0;               // the replay page: 0 not loaded, 1 loaded, 2 its picture taken
  Texture held, page_picture, page_under, card;
  std::thread loader;
  ~HighlightsView() { if (loader.joinable()) loader.join(); }
};
std::unique_ptr<HighlightsView> g_highlights;

void highlights_load(HighlightsView& v) {
  if (v.loader.joinable()) v.loader.join();
  gx::sync();   // the frames the GX thread may still draw read the old models' memory
  v.state = 0;
  v.busy = HighlightsView::Idle;
  v.page_state = 0;
  v.drawn = v.keep = v.kept = v.show_reel = false;
  v.menu.reset();
  v.canvas.reset();
  v.opens = g_live_opens;
  const LiveOptions& o = *g_corner_options;
  Environment env = make_environment(*o.settings, o.settings_path, o.hwnd, o.version, o.crt_status);
  env.live = true;
  env.lobby.port_color = lobby_access(o.hwnd, o.settings_path).port_color;
  v.canvas = std::make_unique<Canvas>();
  v.menu = std::make_unique<Menu>(*o.settings, env);
  v.state = 1;
  v.loader = std::thread([&v] {
    const double from = seconds();
    const std::vector<uint8_t> stream = v.stream();
    if (v.counted == 0) {
      v.counted = replay::compute_stats(stream, v.stats) ? 1 : -1;
      host::log("results: statistics %s in %.0f ms", v.counted == 1 ? "ready" : "missing", (seconds() - from) * 1000.0);
    }
    v.stats.summary.clips = v.clips;
    v.stats.summary.start_at = v.start_at;
    const auto picture = [&v](int w, int h, uint8_t format) {
      const std::vector<uint8_t> none((size_t)w * h * (format == RGBA8 ? 4 : 2));
      return v.canvas->upload(none.data(), none.size(), w, h, format);
    };
    const bool ok = v.menu->highlights_load(*v.canvas, stream, v.list, v.stats.combos);
    if (ok) {
      v.held = picture(Menu::kHeldW, Menu::kHeldH, RGB565);
      v.page_picture = picture(640, 480, RGB565);
      v.page_under = picture(640, 480, RGBA8);
    }
    if (ok) host::log("results: %zu highlights ready in %.0f ms (%u KB)", v.list.size(), (seconds() - from) * 1000.0, v.canvas->memory_used() / 1024);
    else host::log("results: no highlights (%s)", v.list.empty() ? "no KOs to show" : "the match could not be loaded");
    v.state = ok ? 2 : 0;
  });
}
}  // namespace

void highlights_open(std::function<std::vector<uint8_t>()> stream, std::vector<int32_t> clips, std::string start_at) {
  highlights_close();
  if (!g_corner_options || !g_corner_options->settings || g_live || !stream) return;
  g_highlights = std::make_unique<HighlightsView>();
  g_highlights->stream = std::move(stream);
  g_highlights->clips = std::move(clips);
  g_highlights->start_at = std::move(start_at);
  highlights_load(*g_highlights);
}
void highlights_join() {
  if (g_highlights && g_highlights->loader.joinable()) g_highlights->loader.join();
}
int highlights_state() {
  if (!g_highlights) return 0;
  HighlightsView& v = *g_highlights;
  if (!g_live && v.opens != g_live_opens) highlights_load(v);   // the launcher was open over the game: it took the models' memory
  if (v.state == 2) {
    v.loader.join();
    v.reel = HighlightReel(v.list);
    v.at = v.list.front().from;
    v.menu->results_match(v.counted == 1 ? &v.stats : nullptr);
    v.state = 3;
  }
  return v.state == 3 ? 2 : (int)v.state;
}
int highlights_stats(const replay::Stats*& out) {
  const int state = g_highlights ? (int)g_highlights->counted : -1;
  out = state == 1 ? &g_highlights->stats : nullptr;
  return state;
}
namespace {
// Frames this close are stepped to as they are drawn; farther ones are made ready on the thread.
bool near_frame(int32_t at, int32_t want) { return want >= at && want - at <= 6; }

void models_to(HighlightsView& v, int32_t frame) {
  v.busy = HighlightsView::Seek;
  v.seek_to = frame;
  v.done = false;
  v.loader = std::thread([&v, frame] { v.menu->highlights_seek(frame); v.done = true; });
}

// The tab's presses, and which tab.
void tabs_input(HighlightsView& v, const Buttons& in, HighlightsTabs& t) {
  Menu& m = *v.menu;
  const auto sound = [](int s) { host::audio_ui_sound(s + 1); };
  if (!t.big) {
    if (v.tab == 1) m.timeline_close();
    if (v.tab == 2) m.results_say("");
    v.tab = 0;
    return;
  }
  if ((in.l || in.r) && !m.timeline_cut() && !m.timeline_use()) {
    if (v.tab == 1) m.timeline_close();
    v.tab = (v.tab + (in.r ? 1 : 2)) % 3;
    if (v.tab == 1) {
      const Highlight& h = v.reel.now();
      m.timeline_open(h.by, h.who, h.ko);
      v.kept = v.drawn = false;
    }
    if (v.tab == 2) m.results_say("");
    if (v.tab == 0) v.reel.restart();
    sound(kSoundMove);
  } else if (v.tab == 1) {
    t.practise = m.timeline_step(in, &t.back) == Outcome::Play;
  } else if (in.b) {
    t.back = true;
  } else if (v.tab == 2 && in.a) {
    const std::string why = !t.manager.empty() ? t.manager : t.path.empty() ? "Its replay isn't saved yet" : "";
    t.open_manager = why.empty();
    if (!why.empty()) m.results_say(why);
    sound(why.empty() ? kSoundSelect : kSoundError);
  }
}
}  // namespace

bool highlights_step(bool on, HighlightNow& now, HighlightsTabs& t) {
  if (highlights_state() != 2 || g_live) return false;
  HighlightsView& v = *g_highlights;
  HighlightReel& r = v.reel;
  Menu& m = *v.menu;
  if (v.busy != HighlightsView::Idle && v.done) {
    v.loader.join();
    if (v.busy == HighlightsView::Seek) v.at = v.seek_to;
    else v.page_state = 1;
    v.busy = HighlightsView::Idle;
  }
  m.results_file(t.path, t.practice);
  m.results_tick(v.busy != HighlightsView::Idle);
  tabs_input(v, v.repeat.update(t.held, 1.0 / 60.0), t);
  v.timeline = t.timeline;
  v.page = t.page;
  v.card = t.card;
  v.keep = false;
  const bool idle = v.busy == HighlightsView::Idle;
  bool reel = false;
  if (v.timeline >= 0.5f) {
    const int32_t want = m.timeline_frame();
    if (near_frame(v.at, want)) { if (idle) { v.at = want; v.kept = false; } }
    else if (idle && v.drawn && !v.kept) v.keep = v.kept = true;   // this frame once more, its picture kept
    else if (idle) models_to(v, want);
  } else if (v.page >= 0.5f) {
    if (idle && v.page_state == 0) {
      v.busy = HighlightsView::Page;
      v.done = false;
      v.loader = std::thread([&v] { v.menu->results_page_load(*v.canvas); v.done = true; });
    }
  } else if (on) {
    reel = true;
    const int32_t next = r.coming();
    if (next != INT32_MIN) {   // in the black before the next highlight it is made ready
      if (idle && v.at != next) models_to(v, next);
    } else if (idle && !near_frame(v.at, r.frame())) {   // back from another tab
      models_to(v, r.frame());
    }
    const bool waits = v.busy != HighlightsView::Idle && (r.last_frame() || v.seek_to == r.frame() || v.busy == HighlightsView::Page);
    if (!waits && v.tab == 0) r.step();   // (not ready: the black lasts a little longer)
    if (v.busy == HighlightsView::Idle && r.coming() == INT32_MIN && near_frame(v.at, r.frame())) v.at = r.frame();
    else reel = false;
  }
  v.drawn = v.timeline >= 0.5f && v.busy == HighlightsView::Idle;
  v.show_reel = reel;
  now = {r.now().by, r.now().who, r.now().ko, r.now().hits, r.now().damage, reel || r.coming() != INT32_MIN ? r.bright() : 0.0f};
  t.tab = v.tab;
  t.playing = m.timeline_playing();
  t.cut = m.timeline_cut();
  t.use = m.timeline_use();
  t.zoom = m.timeline_zoom();
  return true;
}
void highlights_draw(float x0, float y0, float x1, float y1, float alpha) {
  if (g_live || highlights_state() != 2) return;
  HighlightsView& v = *g_highlights;
  const float reel = v.show_reel ? v.reel.bright() * alpha : 0.0f;
  if (reel <= 0 && v.timeline < 0.5f && v.page < 0.5f) return;   // (the game's own black is there)
  gx::overlay_begin();
  v.canvas->begin_frame();
  if (v.timeline >= 0.5f) {
    v.menu->timeline_draw(*v.canvas, v.at, v.busy == HighlightsView::Idle, v.kept && !v.keep ? &v.held : nullptr, v.keep ? &v.held : nullptr, v.card,
                          v.timeline * 2 - 1);
  } else if (v.page >= 0.5f) {
    if (v.page_state == 1) {
      v.page_state = 2;
      v.menu->results_page_picture(*v.canvas, v.page_picture, v.page_under);
    }
    v.menu->results_page_draw(*v.canvas, v.page_state == 2 ? v.page_picture : Texture(), v.page * 2 - 1);
  } else {
    v.menu->highlights_draw(*v.canvas, x0, y0, x1, y1, v.reel.frame(), reel);
  }
  v.canvas->end_overlay();
  gx::overlay_end();
}
void highlights_close() {
  if (!g_highlights) return;
  highlights_join();
  gx::sync();
  g_highlights.reset();
}

// ---- Training CE's event menu: the recorded examples on its television ----
namespace {
struct ClipView {
  Environment env;
  std::unique_ptr<Canvas> canvas;   // the in-game menu's memory, its upper part (a lobby's notice can be there too)
  std::unique_ptr<Menu> menu;       // only its replay preview is used
  EventClip clip;
  std::string name;
  uint32_t opens = 0;
  enum { None, Loading, Seeking, Ready, Failed } state = None;
  std::atomic<bool> done{false};
  bool ok = false;                  // the thread's until `done`
  int32_t at = 0, seek_to = 0;
  ClipAsk shown;                    // what the next picture has; bright 0: nothing
  bool closing = false;
  int quiet = 0;                    // finished frames since the menu last asked
  std::thread worker;
  ~ClipView() { if (worker.joinable()) worker.join(); }
};
std::unique_ptr<ClipView> g_clips;

void clip_load(ClipView& v, const ClipAsk& ask) {
  gx::sync();   // the frames the GX thread may still draw read the old models' memory
  v.name = ask.name;
  v.opens = g_live_opens;
  v.state = ClipView::Loading;
  v.done = v.ok = false;
  v.worker = std::thread([&v, file = ask.file, size = ask.size] {
    const double from = seconds();
    v.menu.reset();
    v.canvas.reset();
    v.ok = open_clip(file, size, v.clip);
    if (v.ok && !v.clip.poles.empty()) {
      std::ifstream f(host::training_ce_folder() / "wavedash.dat", std::ios::binary);
      if (f) v.clip.pole_file.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    if (v.ok) {
      v.canvas = std::make_unique<Canvas>();
      v.canvas->memory_upper();
      v.menu = std::make_unique<Menu>(*g_corner_options->settings, v.env);
      v.ok = v.menu->clip_load(*v.canvas, v.clip);
    }
    if (v.ok) host::log("event menu: %s ready in %.0f ms (%u KB)", v.name.c_str(), (seconds() - from) * 1000.0, v.canvas->memory_used() / 1024);
    else host::log("event menu: %s can't be shown", v.name.c_str());
    v.done = true;
  });
}
}  // namespace

int clips_step(const ClipAsk& ask, ClipNow& now) {
  if (!g_corner_options || !g_corner_options->settings || !ask.file) return 0;
  if (!g_clips) {
    g_clips = std::make_unique<ClipView>();
    const LiveOptions& o = *g_corner_options;
    g_clips->env = make_environment(*o.settings, o.settings_path, o.hwnd, o.version, o.crt_status);
    g_clips->env.live = true;
  }
  ClipView& v = *g_clips;
  v.closing = false;
  v.quiet = 0;
  v.shown.bright = 0;
  if (g_live) return 1;
  if (v.state == ClipView::Loading || v.state == ClipView::Seeking) {   // (clips_join may have waited for the thread already)
    if (!v.done) return 1;
    if (v.worker.joinable()) v.worker.join();
    if (v.state == ClipView::Seeking) v.at = v.seek_to;
    else v.at = v.clip.from;
    v.state = v.ok ? ClipView::Ready : ClipView::Failed;
  }
  if (v.state == ClipView::None || v.name != ask.name || v.opens != g_live_opens) { clip_load(v, ask); return 1; }
  if (v.state == ClipView::Failed) return 0;
  const int32_t want = std::min(v.clip.from + std::max(ask.frame, 0), v.clip.to);
  if (!near_frame(v.at, want)) {
    v.state = ClipView::Seeking;
    v.seek_to = want;
    v.done = false;
    v.worker = std::thread([&v, want] { v.menu->highlights_seek(want); v.done = true; });
    return 1;
  }
  v.at = want;
  v.shown = ask;
  now.length = v.clip.to - v.clip.from + 1;
  now.pad = v.clip.pads[(size_t)(want - v.clip.from)];
  return 2;
}
void clips_tick() {
  if (!g_clips) return;
  ClipView& v = *g_clips;
  if (++v.quiet > 10) v.closing = true;
  if (!v.closing || (v.worker.joinable() && !v.done)) return;
  gx::sync();
  g_clips.reset();
}
void clips_draw() {
  if (!g_clips) return;
  ClipView& v = *g_clips;
  if (v.closing || g_live || v.state != ClipView::Ready || v.shown.bright <= 0 || v.opens != g_live_opens) return;
  gx::overlay_begin();
  v.canvas->begin_frame();
  v.menu->clip_draw(*v.canvas, v.shown.x0, v.shown.y0, v.shown.x1, v.shown.y1, v.clip, v.at, v.shown.bright);
  v.canvas->end_overlay();
  gx::overlay_end();
}
void clips_join() {
  if (g_clips && g_clips->worker.joinable() && !g_clips->done) g_clips->worker.join();
  // (a thread that is done is joined in the next clips_step, which reads what it did)
}
void clips_close() {
  if (g_clips) g_clips->closing = true;
}

Outcome live_frame(std::string* page) {
  if (!g_live) return Outcome::None;
  Live& l = *g_live;
  // The game's next display copy: the preview window's picture, or hidden while a preview scene loads.
  gx::set_display_capture(preview::picture_ready() ? Canvas::kGamePicture : kHiddenPicture, Canvas::kXfb);
  // The game's drawing state, put back before it draws again. Not between two halves of a command.
  const std::shared_ptr<gx::SavedState> state = gx::save_state();
  if (!state) return Outcome::None;
  if (host::window_closed()) { close_live(); gx::restore_state(*state); return Outcome::Quit; }
  const double now = seconds();
  const double dt = std::clamp(now - l.last, 0.0, 0.1);
  l.last = now;
  Buttons held = read_held((HWND)l.options.hwnd);
  if (host::window_take_escape()) held.b = true;
  const Outcome o = l.menu->update(l.repeat.update(held, dt), dt);
  g_text_mode = o == Outcome::None && l.menu->wants_text();
  if (o != Outcome::None) {
    lobby_music("");
    if (page) *page = l.menu->page_name();
    host::log("launcher: %s", o == Outcome::Play ? "back to the game" : o == Outcome::Quit ? "quit" : "restart");
    close_live();
    gx::restore_state(*state);
    return o;
  }
  l.canvas->begin_frame();
  l.menu->draw(*l.canvas);
  replay_audio::drawn();
  l.canvas->end_frame(Color(0, 0, 0));
  gx::restore_state(*state);
  return Outcome::None;
}

}  // namespace launcher
