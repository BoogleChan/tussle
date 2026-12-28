// Win32 window, message pump, keyboard + XInput controller mapping to GameCube pads.
// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include "test_env.h"
#include <windows.h>
#include <xinput.h>
#include <hidsdi.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <algorithm>
#include <atomic>
#include <thread>
#include <memory>
#include "audio.h"
#include "host.h"
#include "early_input.h"
#include "sim_work.h"
#include "window.h"
#include "fullscreen_keep.h"
#include "input_bindings.h"
#include "input_devices.h"
#include "hid_pad.h"
#include "playstation_pad.h"
#include "typing_keys.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "xinput9_1_0.lib")

namespace host {

namespace {
HWND g_hwnd = nullptr;
bool g_keys[256];
std::mutex g_keys_mutex;
TypingKeys g_typing;   // under g_keys_mutex
std::atomic<bool> g_caps{false};   // Caps Lock, as this window's messages tell it (GetKeyState is per thread)
bool g_closed = false;
int g_client_w = 1280, g_client_h = 960;
ResizeCallback g_on_resize;
DpiCallback g_on_dpi;
std::atomic<bool> g_fullscreen_toggle{false};
bool g_fullscreen = false;   // borderless over the monitor (window_set_fullscreen)
FullscreenKeep g_keep;       // the window's thread only
wchar_t g_fullscreen_monitor[CCHDEVICENAME] = L"";   // the monitor it was made fullscreen on
// The windowed client area's width:height, the picture's aspect (window_set_aspect); 0 = any shape.
std::atomic<float> g_window_aspect{0.0f};
std::atomic<bool> g_aspect_fit{false};   // fit the client area to it at the next window_pump
void snap_sizing(RECT* r, WPARAM edge, float aspect);   // below
std::atomic<bool> g_activated{false};   // the game window came back to the front (WM_ACTIVATEAPP)
std::atomic<bool> g_escape_press{false};
std::atomic<bool> g_capturing{false};   // a control rebind is waiting for its key (input_begin_capture)
MessageCallback g_on_message;
std::atomic<bool> g_ui_capture{false};
std::atomic<bool> g_show_pointer{false};   // window_show_pointer
std::atomic<uint16_t> g_ui_withheld{0};
std::atomic<uint16_t> g_menu_buttons{0};
std::atomic<bool> g_menu_request{false};
std::atomic<bool> g_hold_until_release{false};
bool g_menu_buttons_held = false;   // input_poll's thread only
std::atomic<uint16_t> g_clip_buttons{0};
std::atomic<uint32_t> g_clip_events{0};   // 1 pressed, 2 confirmed, 4 dropped (input_take_clip_events)
bool g_clip_held = false, g_clip_spoiled = false;   // input_poll's thread only
std::mutex g_ui_pad_mutex;
PadState g_ui_pad{};
PadState g_ui_pads[4]{};
bool g_ui_has_pad = false;
bool g_ui_gamecube = false;
void raw_input(HRAWINPUT raw);
void input_device_removed(HANDLE device);
bool pad_input_thread_start();   // below, after raw_input

// The pointer also goes away after it has rested over the game for a few seconds in the two cases
// the rule below leaves it up: a menu or panel is open (a player driving it with a controller does
// not need the arrow), and the game window is not the focused one. It comes back the moment the
// mouse moves. The window thread only (wnd_proc and window_pump).
constexpr ULONGLONG kPointerRestMs = 2500;
ULONGLONG g_pointer_moved = 0;      // tick of the last real mouse movement over the window
LPARAM g_pointer_at = -1;           // where it was then (client coordinates as WM_MOUSEMOVE packs them)
bool g_pointer_rested = false;      // hidden by the rest rule, until the next movement

std::atomic<bool> g_has_focus{false};
bool window_focused(HWND h) { return GetForegroundWindow() == h; }
// Files dropped on the window (window_take_dropped): Cosmetics > Audio adds them as songs.
std::mutex g_dropped_mutex;
std::vector<std::string> g_dropped;

LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_MOUSEMOVE && l != g_pointer_at) {   // Windows also sends this when nothing moved
    g_pointer_at = l;
    g_pointer_moved = GetTickCount64();
    g_pointer_rested = false;
  }
  if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT && g_pointer_rested) { SetCursor(nullptr); return TRUE; }
  // MELEE_TEST_BIG_WINDOW=1 (hidden test runs): a --window larger than this PC's desktop is kept
  // (1440p and ultrawide on a 1080p desktop); Windows otherwise caps it at the screen.
  if (m == WM_GETMINMAXINFO) {
    static const bool big = [] { const char* v = host::test_env::getenv("MELEE_TEST_BIG_WINDOW"); return v && *v == '1'; }();
    if (big) { auto* mmi = reinterpret_cast<MINMAXINFO*>(l); mmi->ptMaxTrackSize = POINT{16384, 16384}; mmi->ptMaxSize = POINT{16384, 16384}; return 0; }
  }
  // No mouse pointer over the game while it has focus and no menu wants it. The pointer has nothing
  // to do there, and after alt-tabbing back from a music player it sat in the middle of the screen
  // for the rest of the match. It comes back the moment focus leaves.
  if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT && !g_ui_capture.load() && !g_show_pointer.load() && window_focused(h)) { SetCursor(nullptr); return TRUE; }
  if (g_on_message && g_on_message(h, m, w, l)) return 1;
  switch (m) {
    case WM_CLOSE: g_closed = true; request_user_exit(); return 0;
    case WM_APP + 7:   // kCursorRefresh, see window_input_capture
      if (window_focused(h)) SetCursor(w ? LoadCursor(nullptr, IDC_ARROW) : nullptr);
      return 0;
    case WM_SETFOCUS: g_has_focus = true; g_caps = (GetKeyState(VK_CAPITAL) & 1) != 0; break;
    case WM_INPUT: raw_input((HRAWINPUT)l); return 0;
    case WM_INPUT_DEVICE_CHANGE: if (w == GIDC_REMOVAL) input_device_removed((HANDLE)l); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_SYSKEYDOWN:
      // Alt+Enter, first press only.
      if (w == VK_RETURN && (l & (1 << 29)) && !(l & (1 << 30))) { g_fullscreen_toggle.store(true); return 0; }
      break;
    case WM_SYSCHAR: if (w == VK_RETURN) return 0; break;   // no beep for Alt+Enter
    // Alt pressed and released alone opens the window menu in keyboard mode, and Windows then runs
    // its modal menu loop on this thread: the renderer draws nothing until another key ends it.
    case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU) return 0; break;
    case WM_KEYDOWN: {
      // Esc: first key-down of a press only (bit 30 is set on auto-repeats).
      if (w == VK_ESCAPE && !(l & (1 << 30))) g_escape_press.store(true);
      g_caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
      std::lock_guard<std::mutex> lock(g_keys_mutex); if (w < 256) g_keys[w] = true; return 0;
    }
    case WM_KEYUP: { std::lock_guard<std::mutex> lock(g_keys_mutex); if (w < 256) g_keys[w] = false; return 0; }
    case WM_DROPFILES: {
      const HDROP drop = (HDROP)w;
      const UINT n = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
      std::lock_guard<std::mutex> lock(g_dropped_mutex);
      for (UINT i = 0; i < n && g_dropped.size() < 64; ++i) {
        wchar_t path[1024];
        const UINT len = DragQueryFileW(drop, i, path, 1024);
        if (!len || len >= 1024) continue;
        std::string utf8((size_t)WideCharToMultiByte(CP_UTF8, 0, path, (int)len, nullptr, 0, nullptr, nullptr), '\0');
        WideCharToMultiByte(CP_UTF8, 0, path, (int)len, utf8.data(), (int)utf8.size(), nullptr, nullptr);
        g_dropped.push_back(std::move(utf8));
      }
      DragFinish(drop);
      return 0;
    }
    case WM_SIZING:
      if (!g_fullscreen) {
        const float aspect = g_window_aspect.load();
        if (aspect > 0.0f) { snap_sizing((RECT*)l, w, aspect); return TRUE; }
      }
      break;
    case WM_SIZE:
      if (w == SIZE_MINIMIZED) host::log("window: minimized");
      if (w != SIZE_MINIMIZED) {
        g_client_w = LOWORD(l); g_client_h = HIWORD(l);
        if (g_on_resize && g_client_w > 0 && g_client_h > 0) g_on_resize(g_client_w, g_client_h);
        if (g_fullscreen) g_keep.window_moved(GetTickCount64());
      }
      return 0;
    case WM_MOVE:
      if (g_fullscreen) g_keep.window_moved(GetTickCount64());
      break;
    // The window moved to a monitor with another DPI. The callback hears the new DPI first, so the
    // frame drawn by the resize below is already at the new scale.
    case WM_DPICHANGED:
      if (g_on_dpi) {
        g_on_dpi(HIWORD(w));
        const RECT* to = (const RECT*)l;
        SetWindowPos(h, nullptr, to->left, to->top, to->right - to->left, to->bottom - to->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
      }
      break;
    case WM_KILLFOCUS: { g_has_focus = false; std::lock_guard<std::mutex> lock(g_keys_mutex); std::memset(g_keys, 0, sizeof g_keys); return 0; }
    // For stutter reports: switching away, a minimized window and a desktop mode change all change
    // how Windows presents the game, so the log marks when each happened.
    case WM_ACTIVATEAPP:
      host::log(w ? "window: the game is in front again" : "window: another program took the focus");
      if (w) g_activated.store(true);
      break;
    case WM_DISPLAYCHANGE:
      host::log("window: the desktop display mode changed to %ux%u, %u bits", (unsigned)LOWORD(l), (unsigned)HIWORD(l), (unsigned)w);
      g_keep.display_changed(GetTickCount64());
      break;
  }
  return DefWindowProcW(h, m, w, l);
}
}  // namespace

void window_prefer_vulkan(bool) {}   // a Win32 window takes any renderer

std::vector<std::string> window_take_dropped() {
  std::lock_guard<std::mutex> lock(g_dropped_mutex);
  std::vector<std::string> out;
  out.swap(g_dropped);
  return out;
}

void* window_create(int w, int h, const wchar_t* title, bool visible) {
  HINSTANCE inst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.hInstance = inst; wc.lpfnWndProc = wnd_proc; wc.lpszClassName = L"MeleePortWindow"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  // Resource id 1 is the application icon compiled in from the app's resource file. hIcon is the large
  // one (Alt-Tab, the window menu) and hIconSm the 16px one in the title bar; without these the
  // window shows Windows' default application icon even though Explorer shows ours.
  wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
  wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
  wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);   // black, not white, before the first present
  RegisterClassExW(&wc);
  // Usage 0x05 is Game Pad, which is what a DualShock calls itself. A Switch Pro Controller calls
  // itself usage 0x04, Joystick, so registering only 0x05 means its reports never arrive at all.
  // Anything else on 0x04 is filtered out by device id below, as it already was on 0x05.
  RAWINPUTDEVICE rid[2]{};
  // RIDEV_DEVNOTIFY: WM_INPUT_DEVICE_CHANGE when a pad is plugged in or pulled out.
  rid[0].usUsagePage = 0x01; rid[0].usUsage = 0x05; rid[0].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
  rid[1].usUsagePage = 0x01; rid[1].usUsage = 0x04; rid[1].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
  RECT r{0, 0, w, h};
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  // On Windows' main display, centred: fullscreen then covers that display (it takes the monitor the
  // window is on). CW_USEDEFAULT could put it on another monitor.
  int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
  MONITORINFO primary{sizeof primary};
  if (GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary)) {
    const RECT& a = primary.rcWork;
    x = a.left + std::max(0L, ((a.right - a.left) - (r.right - r.left)) / 2);
    y = a.top + std::max(0L, ((a.bottom - a.top) - (r.bottom - r.top)) / 2);
  }
  g_hwnd = CreateWindowExW(0, wc.lpszClassName, title, WS_OVERLAPPEDWINDOW, x, y,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
  if (!g_hwnd) die("cannot create native window");
  DragAcceptFiles(g_hwnd, TRUE);   // window_take_dropped
  if (!pad_input_thread_start()) {
    rid[0].hwndTarget = g_hwnd; rid[1].hwndTarget = g_hwnd;
    RegisterRawInputDevices(rid, 2, sizeof rid[0]);
    log("input: HID pads read on the window's thread (their own thread did not start)");
  }
  g_closed = false;
  g_client_w = w; g_client_h = h;
  if (visible) ShowWindow(g_hwnd, SW_SHOW);
  return g_hwnd;
}

void window_set_fullscreen(bool enabled) {
  static WINDOWPLACEMENT saved{sizeof(WINDOWPLACEMENT)};
  bool& fullscreen = g_fullscreen;
  if (!g_hwnd || enabled == fullscreen) return;
  if (enabled) {
    GetWindowPlacement(g_hwnd, &saved);
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &info)) return;
    wcscpy_s(g_fullscreen_monitor, info.szDevice);
    // Keep WS_VISIBLE: replacing the style with a bare WS_POPUP hid the window, so the desktop
    // compositor stopped showing our frames (black screen with a stale frame of the old window).
    SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(g_hwnd, HWND_TOP, info.rcMonitor.left, info.rcMonitor.top,
                 info.rcMonitor.right-info.rcMonitor.left, info.rcMonitor.bottom-info.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
  } else {
    fullscreen = false;   // first: keep_fullscreen (the window's thread) must not take the window back
    SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    SetWindowPlacement(g_hwnd, &saved);
    SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
  }
  fullscreen = enabled;
  if (!enabled) g_aspect_fit.store(true);   // back in a window: its shape follows the picture again
}

bool window_is_fullscreen() { return g_fullscreen; }

namespace {
// The fullscreen window over its whole monitor again after a display went away and came back, or its
// mode changed (fullscreen_keep.h). It goes back to the monitor it was on; while that one is gone it
// covers the one Windows put it on. Moved by the player (Win+Shift+arrow), it stays where they put it.
void keep_fullscreen() {
  const uint64_t now = GetTickCount64();
  // Exclusive fullscreen is the renderer's: Windows ends it with the display, and the renderer enters
  // it again as after Alt+Tab.
  if (g_keep.settled(now) && g_has_focus) g_activated.store(true);
  if (!g_keep.due(now) || !g_hwnd || !g_fullscreen || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) return;
  struct Find { const wchar_t* name; RECT rect; bool found; } home{g_fullscreen_monitor, {}, false};
  EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
    Find& f = *(Find*)data;
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, &info) || wcscmp(info.szDevice, f.name)) return TRUE;
    f.rect = info.rcMonitor; f.found = true;
    return FALSE;
  }, (LPARAM)&home);
  RECT to = home.rect;
  if (!home.found || !g_keep.display_changing(now)) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &info)) return;
    to = info.rcMonitor;
    if (home.found) wcscpy_s(g_fullscreen_monitor, info.szDevice);
  }
  RECT at{};
  if (IsRectEmpty(&to) || !GetWindowRect(g_hwnd, &at) || EqualRect(&at, &to)) return;
  host::log("window: fullscreen again after a display change: %ldx%ld at %ld,%ld -> %ldx%ld at %ld,%ld", at.right - at.left,
            at.bottom - at.top, at.left, at.top, to.right - to.left, to.bottom - to.top, to.left, to.top);
  SetWindowPos(g_hwnd, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

std::atomic<uint64_t> g_pending_client_size{0};   // (w << 32) | h, 0 = nothing requested

// SetWindowPos on a window owned by another thread blocks until that thread pumps, so the request
// is applied from window_pump instead: PeekMessage only ever succeeds on the owning thread.
void apply_client_size(int w, int h) {
  if (!g_hwnd || g_fullscreen || w < 320 || h < 240) return;
  // The picture's aspect (window_set_aspect): the width follows the height asked for, so the
  // picture fills the window with no bars. Hidden windows (automated runs) keep the size asked for.
  const float aspect = IsWindowVisible(g_hwnd) ? g_window_aspect.load() : 0.0f;
  if (aspect > 0.0f) w = (int)std::lround(h * aspect);
  MONITORINFO info{sizeof(info)};
  if (GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &info)) {
    // A client area larger than the monitor's work area leaves the title bar off screen with no way
    // to drag it back, so cap it at what the desktop can actually show.
    RECT frame{0, 0, w, h};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    long max_w = info.rcWork.right - info.rcWork.left - ((frame.right - frame.left) - w);
    long max_h = info.rcWork.bottom - info.rcWork.top - ((frame.bottom - frame.top) - h);
    if (w > max_w) { w = (int)max_w; if (aspect > 0.0f) h = (int)std::lround(w / aspect); }
    if (h > max_h) { h = (int)max_h; if (aspect > 0.0f) w = (int)std::lround(h * aspect); }
  }
  if (w == g_client_w && h == g_client_h) return;
  RECT r{0, 0, w, h};
  AdjustWindowRect(&r, (DWORD)GetWindowLongPtrW(g_hwnd, GWL_STYLE), FALSE);
  SetWindowPos(g_hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  // AdjustWindowRect uses the system DPI, which is not this window's DPI on a scaled display, so
  // measure what the client area actually became and correct the frame by the difference. Windows
  // also caps a resizable window at its maximum tracking size, and that cap is not ours to beat:
  // one correction, not a loop.
  RECT client{};
  if (!GetClientRect(g_hwnd, &client)) return;
  int got_w = client.right, got_h = client.bottom;
  if (got_w == w && got_h == h) return;
  RECT frame{};
  if (!GetWindowRect(g_hwnd, &frame)) return;
  SetWindowPos(g_hwnd, nullptr, 0, 0, (frame.right - frame.left) + (w - got_w), (frame.bottom - frame.top) + (h - got_h),
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
// The client area made the picture's shape, keeping its height (window_pump, the window's thread).
// Not while fullscreen, maximized or minimized: there the renderer's bars stay.
void fit_client_to_aspect() {
  const float aspect = g_window_aspect.load();
  if (!g_hwnd || g_fullscreen || aspect <= 0.0f || !IsWindowVisible(g_hwnd) || IsZoomed(g_hwnd) || IsIconic(g_hwnd)) return;
  RECT client{};
  if (!GetClientRect(g_hwnd, &client) || client.bottom < 240) return;
  if (std::abs(client.right - (int)std::lround(client.bottom * aspect)) <= 1) return;
  apply_client_size((int)std::lround(client.bottom * aspect), client.bottom);
}

// WM_SIZING: a drag of the window's edge or corner keeps the client area at the picture's aspect.
// The edge dragged leads (a side edge sets the width, the top or bottom the height); a corner
// follows whichever way the pointer went further. The opposite edge stays where it is.
void snap_sizing(RECT* r, WPARAM edge, float aspect) {
  RECT outer{}, client{};
  if (!GetWindowRect(g_hwnd, &outer) || !GetClientRect(g_hwnd, &client)) return;
  const int fx = (outer.right - outer.left) - client.right, fy = (outer.bottom - outer.top) - client.bottom;
  int cw = std::max(1, (int)(r->right - r->left) - fx), ch = std::max(1, (int)(r->bottom - r->top) - fy);
  bool height_from_width;
  if (edge == WMSZ_LEFT || edge == WMSZ_RIGHT) height_from_width = true;
  else if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM) height_from_width = false;
  else height_from_width = cw >= ch * aspect;
  if (height_from_width) ch = std::max(1, (int)std::lround(cw / aspect));
  else cw = std::max(1, (int)std::lround(ch * aspect));
  const bool top = edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT;
  const bool left = edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT;
  if (top) r->top = r->bottom - (ch + fy); else r->bottom = r->top + ch + fy;
  if (left) r->left = r->right - (cw + fx); else r->right = r->left + cw + fx;
}
}  // namespace

void window_set_aspect(float aspect) {
  if (!(aspect > 0.2f && aspect < 5.0f)) aspect = 0.0f;
  if (g_window_aspect.exchange(aspect) != aspect && aspect > 0.0f) g_aspect_fit.store(true);
}

// The resolution picker in the PC settings panel. WM_SIZE then reaches the resize callback, which
// recreates the swapchain buffers and the EFB, so the new size applies without a restart.
void window_set_client_size(int w, int h) {
  if (w < 320 || h < 240) return;
  g_pending_client_size.store(((uint64_t)(uint32_t)w << 32) | (uint32_t)h);
}

static double query_refresh_rate();

// The settings panel asks for this on every frame it draws the Video tab (the default frame rate
// follows the monitor), and the answer comes from the display driver through the kernel, which some
// drivers make slow. A monitor's rate does not change from one frame to the next: ask once a second.
double window_refresh_rate() {
  static std::atomic<double> cached{0.0};
  static std::atomic<int64_t> cached_at{0};
  LARGE_INTEGER now, freq;
  QueryPerformanceCounter(&now); QueryPerformanceFrequency(&freq);
  const double value = cached.load(std::memory_order_relaxed);
  if (value > 0.0 && now.QuadPart - cached_at.load(std::memory_order_relaxed) < freq.QuadPart) return value;
  const double fresh = query_refresh_rate();
  cached.store(fresh, std::memory_order_relaxed);
  cached_at.store(now.QuadPart, std::memory_order_relaxed);
  return fresh;
}

static double query_refresh_rate() {
  MONITORINFOEXW monitor{}; monitor.cbSize = sizeof(monitor);
  if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return 60.0;
  // DisplayConfig retains rational rates (e.g. 60000/1001) that DEVMODE rounds.
  for (int attempt = 0; attempt < 3; ++attempt) {
    UINT32 paths_count = 0, modes_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths_count, &modes_count) != ERROR_SUCCESS) break;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(paths_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modes_count);
    LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths_count, paths.data(), &modes_count, modes.data(), nullptr);
    if (status == ERROR_INSUFFICIENT_BUFFER) continue;
    if (status != ERROR_SUCCESS) break;
    for (UINT32 i = 0; i < paths_count; ++i) {
      const auto& path = paths[i];
      DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
      source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
      source.header.size = sizeof(source); source.header.adapterId = path.sourceInfo.adapterId;
      source.header.id = path.sourceInfo.id;
      if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, monitor.szDevice)) continue;
      const auto rate = path.targetInfo.refreshRate;
      if (rate.Numerator && rate.Denominator) return double(rate.Numerator) / rate.Denominator;
    }
    break;
  }
  DEVMODEW mode{}; mode.dmSize = sizeof(mode);
  if (EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1) return mode.dmDisplayFrequency;
  return 60.0;
}

void window_set_message_callback(MessageCallback cb) { g_on_message = std::move(cb); }
// The pointer is hidden over the game and shown while a menu has input. Windows only asks for the
// cursor again when the mouse moves, so a change tells the window thread to set it straight away.
constexpr UINT kCursorRefresh = WM_APP + 7;
void window_input_capture(bool capture) {
  if (g_ui_capture.exchange(capture) != capture && g_hwnd) PostMessageW(g_hwnd, kCursorRefresh, capture ? 1 : 0, 0);
}
void window_show_pointer(bool show) {
  if (g_show_pointer.exchange(show) != show && g_hwnd && !g_ui_capture.load()) PostMessageW(g_hwnd, kCursorRefresh, show ? 1 : 0, 0);
}
bool window_pointer(float aspect, float* x, float* y, bool* down) {
  POINT p{};
  RECT r{};
  if (!g_hwnd || !window_focused(g_hwnd) || !GetCursorPos(&p) || !ScreenToClient(g_hwnd, &p) || !GetClientRect(g_hwnd, &r)) return false;
  const float ww = (float)std::max<LONG>(r.right, 1), wh = (float)std::max<LONG>(r.bottom, 1);
  float w = ww, h = ww / std::max(aspect, 0.1f);
  if (h > wh) { h = wh; w = wh * aspect; }
  *x = ((float)p.x + 0.5f - (ww - w) / 2) / w * 640;
  *y = ((float)p.y + 0.5f - (wh - h) / 2) / h * 480;
  const bool over = *x >= 0 && *x < 640 && *y >= 0 && *y < 480 && p.x >= 0 && p.y >= 0 && p.x < r.right && p.y < r.bottom;
  *down = over && (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
  return over;
}
void window_withhold_buttons(uint16_t mask) { g_ui_withheld.store(mask, std::memory_order_relaxed); }
bool window_ui_gamecube_pad(PadState& pad) { std::lock_guard<std::mutex> lock(g_ui_pad_mutex); pad = g_ui_pad; return g_ui_gamecube; }
bool window_ui_pads(PadState pads[4]) {
  std::lock_guard<std::mutex> lock(g_ui_pad_mutex);
  for (int i = 0; i < 4; ++i) pads[i] = g_ui_pads[i];
  return g_ui_has_pad;
}
void window_set_resize_callback(ResizeCallback cb) { g_on_resize = std::move(cb); }
void window_set_dpi_callback(DpiCallback cb) { g_on_dpi = std::move(cb); }
bool window_take_fullscreen_toggle() { return g_fullscreen_toggle.exchange(false); }
bool window_take_activation() { return g_activated.exchange(false); }
bool window_take_escape() { return g_escape_press.exchange(false); }

void window_destroy() {
  if (g_hwnd) { DestroyWindow(g_hwnd); g_hwnd = nullptr; }
}

void window_answer_sent() {
  MSG m;
  PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}

void window_pump() {
  if (uint64_t want = g_pending_client_size.exchange(0))
    apply_client_size((int)(want >> 32), (int)(want & 0xFFFFFFFFu));
  if (g_aspect_fit.exchange(false)) fit_client_to_aspect();
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  keep_fullscreen();
  // The rest rule: the pointer has been still over the game's picture for a while.
  if (g_hwnd && !g_pointer_rested && g_pointer_moved && GetTickCount64() - g_pointer_moved >= kPointerRestMs) {
    POINT at;
    RECT client;
    if (GetCursorPos(&at) && WindowFromPoint(at) == g_hwnd && GetClientRect(g_hwnd, &client) &&
        ScreenToClient(g_hwnd, &at) && PtInRect(&client, at)) {
      g_pointer_rested = true;
      SetCursor(nullptr);
    }
  }
}

void window_set_title(const wchar_t* title) { if (g_hwnd) SetWindowTextW(g_hwnd, title); }

// Compiling the pipeline cache on the first launch of a new version keeps the first frame back for
// 20 seconds or more on some machines, with nothing in the game window, which looks like a hang.
// This panel sits over the game window meanwhile and shows how far along the work is.
namespace {
HWND g_loading = nullptr;
HFONT g_loading_title_font = nullptr, g_loading_font = nullptr;
std::wstring g_loading_text;
size_t g_loading_done = 0, g_loading_total = 0;

void loading_fill(HDC dc, const RECT& r, COLORREF color) {
  HBRUSH brush = CreateSolidBrush(color);
  FillRect(dc, &r, brush);
  DeleteObject(brush);
}

LRESULT CALLBACK loading_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_ERASEBKGND) return 1;   // WM_PAINT covers every pixel
  if (m != WM_PAINT) return DefWindowProcW(h, m, w, l);
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  RECT rc;
  GetClientRect(h, &rc);
  loading_fill(dc, rc, RGB(0x14, 0x17, 0x20));
  SetBkMode(dc, TRANSPARENT);
  const int pad = 18;
  RECT title{pad, 12, rc.right - pad, 40};
  SelectObject(dc, g_loading_title_font);
  SetTextColor(dc, RGB(0xF2, 0xF3, 0xF7));
  DrawTextW(dc, window_title_base().c_str(), -1, &title, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
  wchar_t line[192];
  swprintf_s(line, L"%ls   %zu / %zu", g_loading_text.c_str(), g_loading_done, g_loading_total);
  RECT text{pad, 44, rc.right - pad, 66};
  SelectObject(dc, g_loading_font);
  SetTextColor(dc, RGB(0x9A, 0xA3, 0xB5));
  DrawTextW(dc, line, -1, &text, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
  const RECT track{pad, 78, rc.right - pad, 90};
  loading_fill(dc, track, RGB(0x2A, 0x2F, 0x3D));
  if (g_loading_total) {
    RECT bar = track;
    const double f = (double)std::min(g_loading_done, g_loading_total) / (double)g_loading_total;
    bar.right = track.left + (LONG)((track.right - track.left) * f);
    loading_fill(dc, bar, RGB(0x9B, 0x6B, 0xFF));
  }
  EndPaint(h, &ps);
  return 0;
}
}  // namespace

void loading_show(const wchar_t* what, size_t done, size_t total) {
  if (!g_hwnd || !IsWindowVisible(g_hwnd)) return;   // hidden and headless runs show nothing
  if (!g_loading) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc; wc.hInstance = inst; wc.lpfnWndProc = loading_proc;
    wc.lpszClassName = L"MeleePortLoading"; wc.hCursor = LoadCursor(nullptr, IDC_APPSTARTING);
    RegisterClassExW(&wc);
    const int w = 460, h = 108;
    RECT owner{};
    GetWindowRect(g_hwnd, &owner);
    const int x = owner.left + ((owner.right - owner.left) - w) / 2;
    const int y = owner.top + ((owner.bottom - owner.top) - h) / 2;
    g_loading_title_font = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_loading_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    // Owned by the game window, so it stays above it, and never activated, so it takes no focus.
    g_loading = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP | WS_BORDER,
                                x, y, w, h, g_hwnd, nullptr, inst, nullptr);
    if (!g_loading) return;
    ShowWindow(g_loading, SW_SHOWNOACTIVATE);
  }
  g_loading_text = what;
  g_loading_done = done;
  g_loading_total = total;
  InvalidateRect(g_loading, nullptr, FALSE);
  UpdateWindow(g_loading);
  // Retrieving this thread's messages while it waits also keeps Windows from marking the game
  // window as not responding.
  MSG msg;
  while (PeekMessageW(&msg, g_loading, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}

void loading_close() {
  if (g_loading) { DestroyWindow(g_loading); g_loading = nullptr; }
  if (g_loading_title_font) { DeleteObject(g_loading_title_font); g_loading_title_font = nullptr; }
  if (g_loading_font) { DeleteObject(g_loading_font); g_loading_font = nullptr; }
}
bool window_closed() { return g_closed; }
void window_client_size(int* w, int* h) { *w = g_client_w; *h = g_client_h; }

// GameCube button bits (PADStatus.button)
enum : uint16_t {
  PAD_LEFT = 0x0001, PAD_RIGHT = 0x0002, PAD_DOWN = 0x0004, PAD_UP = 0x0008, PAD_Z = 0x0010, PAD_R = 0x0020, PAD_L = 0x0040,
  PAD_A = 0x0100, PAD_B = 0x0200, PAD_X = 0x0400, PAD_Y = 0x0800, PAD_START = 0x1000,
};

KeyBindings g_key_bindings = default_key_bindings();
int g_stick_modifier_percent = 50;
std::array<PadBindings, 4> g_pad_bindings = default_pad_bindings();
std::array<GCBindings, 4> g_gc_bindings = default_gc_bindings();
std::array<PadBindings, 4> g_ds4_bindings = default_ds4_bindings();
std::array<PadBindings, 4> g_swpro_bindings = default_swpro_bindings();
std::array<HidBindings, 4> g_hid_bindings = default_hid_bindings();
PadShape g_pad_shapes[kDeviceKinds][4];
// Who plays as each port: first come, first served (port_seats.h). Read and changed under g_devices_mutex.
std::array<PortSource, 4> g_port_sources{};
// The last state the game actually read, for the on-screen controller overlay. Taken here rather
// than polled again by the renderer, so the overlay shows what the game saw and polling the devices
// stays on one thread at one rate.
std::mutex g_last_pads_mutex;
PadState g_last_pads[4]{};

namespace {
HANDLE g_ds4_devices[4]{};
uint16_t g_ds4_buttons[4]{};
PadState g_ds4_pads[4]{};
std::mutex g_ds4_mutex;

int ds4_slot(HANDLE device) {
  std::lock_guard<std::mutex> lock(g_ds4_mutex);
  for (int i = 0; i < 4; ++i) if (g_ds4_devices[i] == device) return i;
  for (int i = 0; i < 4; ++i) if (!g_ds4_devices[i]) { g_ds4_devices[i] = device; return i; }
  return -1;
}

// Windows said a device is gone. A PlayStation pad's slot is emptied (it used to keep its last
// report, so a direction held while it was unplugged stayed held); the other readers do their own.
void input_device_removed(HANDLE device) {
  {
    std::lock_guard<std::mutex> lock(g_ds4_mutex);
    for (int i = 0; i < 4; ++i)
      if (g_ds4_devices[i] == device) {
        g_ds4_devices[i] = nullptr; g_ds4_buttons[i] = 0; g_ds4_pads[i] = PadState{};
        log("input: PlayStation pad %d disconnected", i + 1);
      }
  }
  hidpad_device_removed(device);
}

bool ds4_device(HANDLE device, bool* dualsense) {
  RID_DEVICE_INFO info{}; info.cbSize = sizeof info;
  UINT size = sizeof info;
  if (GetRawInputDeviceInfoW(device, RIDI_DEVICEINFO, &info, &size) == (UINT)-1 || info.dwType != RIM_TYPEHID) return false;
  *dualsense = dualsense_pad(info.hid.dwVendorId, info.hid.dwProductId);
  return playstation_pad(info.hid.dwVendorId, info.hid.dwProductId);
}

// The decoding lives in playstation_pad.cpp, where it is tested byte by byte (port/tests).
void ds4_report(RAWINPUT* input, bool dualsense) {
  int slot = ds4_slot(input->header.hDevice);
  if (slot < 0 || !input->data.hid.dwSizeHid || !input->data.hid.dwCount) return;
  PadState pad{};
  uint16_t buttons = 0;
  if (!playstation_parse(input->data.hid.bRawData, input->data.hid.dwSizeHid, dualsense, pad, buttons)) return;
  std::lock_guard<std::mutex> lock(g_ds4_mutex); g_ds4_buttons[slot] = buttons; g_ds4_pads[slot] = pad;
}

// One WM_INPUT report, handed to whichever device path recognises it. Devices we do not know about
// (an Xbox pad, which is read through XInput instead, or a flight stick on usage 0x04) fall out of
// both and cost only the fetch.
void raw_input(HRAWINPUT raw) {
  UINT size = 0;
  if (GetRawInputData(raw, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1 || !size) return;
  std::vector<uint8_t> bytes(size);
  if (GetRawInputData(raw, RID_INPUT, bytes.data(), &size, sizeof(RAWINPUTHEADER)) != size) return;
  RAWINPUT* input = reinterpret_cast<RAWINPUT*>(bytes.data());
  if (input->header.dwType != RIM_TYPEHID) return;
  if (bool dualsense = false; ds4_device(input->header.hDevice, &dualsense)) { ds4_report(input, dualsense); return; }
  if (switchpro_raw_input(input->header.hDevice, input->data.hid.bRawData,
                          input->data.hid.dwSizeHid, input->data.hid.dwCount)) return;
  // Anything else that calls itself a gamepad: a B0XX, a Frame1, a vJoy feeder, a third-party pad.
  // It goes last so a device with a reader of its own is never taken by the generic path.
  hidpad_raw_input(input->header.hDevice, input->data.hid.bRawData,
                   input->data.hid.dwSizeHid, input->data.hid.dwCount);
}

// HID pads (a B0XX and other boxes, Frame1, DualShock 4, DualSense, Switch Pro, third-party pads) on
// a thread of their own (MU 1.0.95's window.cpp). Their reports come as WM_INPUT messages, and on the
// game window those waited for window_pump, which runs once a game frame just before the 60 Hz wait:
// a report that came during the wait reached the game a frame late. Here a message-only window takes
// every gamepad and joystick report and the thread sleeps in GetMessage, so each report is decoded
// the moment Windows has it. The readers lock their own state (g_ds4_mutex, hid_pad's and
// switch_pro's g_mutex). MELEE_PAD_THREAD=0 puts them back on the window's thread (for comparing).
LRESULT CALLBACK pad_input_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_INPUT) { raw_input((HRAWINPUT)l); return 0; }
  if (m == WM_INPUT_DEVICE_CHANGE) { if (w == GIDC_REMOVAL) input_device_removed((HANDLE)l); return 0; }
  return DefWindowProcW(h, m, w, l);
}
bool pad_input_thread_start() {
  static std::atomic<int> state{0};   // 0 not tried, 1 running, 2 failed
  if (const int now = state.load()) return now == 1;
  if (const char* v = std::getenv("MELEE_PAD_THREAD"); v && *v == '0') { state = 2; return false; }
  struct Start { std::mutex m; std::condition_variable cv; int result = 0; };
  auto start = std::make_shared<Start>();
  std::thread([start] {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = pad_input_proc; wc.lpszClassName = L"MeleePadInput";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, L"MeleePadInput", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    RAWINPUTDEVICE rid[2]{};
    rid[0].usUsagePage = 0x01; rid[0].usUsage = 0x05; rid[0].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY; rid[0].hwndTarget = hwnd;
    rid[1].usUsagePage = 0x01; rid[1].usUsage = 0x04; rid[1].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY; rid[1].hwndTarget = hwnd;
    const bool ok = hwnd && RegisterRawInputDevices(rid, 2, sizeof rid[0]);
    { std::lock_guard<std::mutex> lock(start->m); start->result = ok ? 1 : 2; }
    start->cv.notify_all();
    if (!ok) { if (hwnd) DestroyWindow(hwnd); return; }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
  }).detach();
  std::unique_lock<std::mutex> lock(start->m);
  start->cv.wait_for(lock, std::chrono::seconds(5), [&] { return start->result != 0; });
  const bool ok = start->result == 1;
  state = ok ? 1 : 2;
  if (ok) log("input: HID pads read on their own thread, as each report arrives");
  return ok;
}
}  // namespace

static bool xinput_state(int idx, XINPUT_STATE* state);   // below, with the helper thread for empty slots

namespace {
// tl/tr are the analog triggers. Melee shields from the analog value, not the digital L/R bit, so a
// script that only pressed L never actually shielded and shield behaviour could not be tested at all.
struct ScriptEntry {
  uint32_t frame;
  uint16_t buttons;
  int8_t sx, sy, cx, cy;
  uint8_t tl, tr;
  int port;
  bool relative = false;
  bool scene_match_relative = false;
  bool match_retrace_relative = false;
};
std::vector<ScriptEntry> g_script;
uint32_t g_script_ports = 1;
// `@match` makes later entries relative to the retrace at which an online match reached frame 1
// (they stay silent until then); `@loop N` repeats the relative section every N frames.
static bool g_script_relative_section = false;
static uint32_t g_script_loop = 0;
static uint32_t g_script_release_after = 0, g_script_release_at = 0;
static std::atomic<uint32_t> g_match_start_retrace{0};
// `@scene <major>[:<minor>]` starts a menu-relative section at the first matching scene. A later
// `@match` in the same script switches subsequent entries to match-frame-relative timing, leaving
// the menu entries on scene retraces and keeping in-match inputs silent until frame 1.
static bool g_script_has_scene_wait = false;
static bool g_script_scene_match_relative = false;
static uint32_t g_scene_wait_major = 0, g_scene_wait_minor = 0;
static bool g_scene_wait_has_minor = false;
static std::atomic<uint32_t> g_scene_start_retrace{0};   // 0 = not observed yet
// `@matchrt` (after `@scene`): later entries count retraces from the start of each match instead
// of match frames, so they keep advancing while the game is paused (the match frame stops there).
// A match frame lower than the last one seen marks a new match and restarts the count.
static bool g_script_match_retrace = false;
static uint32_t g_match_rt_start = 0, g_match_rt_last = 0;

// Turns a Switch controller's raw SWPRO_* bits into GameCube buttons through slot `idx`'s
// remappable table, and returns the same thing as BindAction bit indices for the settings panel.
// The L/R shoulders are digital on this pad, so a press bottoms the analog trigger out the way a
// digital press does on hardware: Melee shields from the trigger value, not from the L/R bit.
// Thirty-two bits back: the two travel actions sit above bit 16.
uint32_t hid_apply_bindings(int idx, uint32_t buttons, PadState& pad, box::State& box_state) {
  const HidBindings& bind = g_hid_bindings[idx];
  // The device's own trigger axes, when it has them, are already in trig_l/trig_r and pass through
  // (they have no source bit to bind); a button on L analog or R analog presses on top of them.
  const uint32_t actions = button_apply_bindings(pad, pad.trig_l, pad.trig_r,
      [&](int i) { return (bind.mask[i] & buttons) != 0; }, [&](int i) { return (int)bind.level[i]; });
  // A box has no analog triggers: its L and R are buttons, and the game needs a full press to see
  // a shield. Light shield on such a device is a firmware feature, reported on an analog axis when
  // the device has one.
  if (pad.button & kActionPadBit[(size_t)BindAction::L] && !pad.trig_l) pad.trig_l = 255;
  if (pad.button & kActionPadBit[(size_t)BindAction::R] && !pad.trig_r) pad.trig_r = 255;
  // Stick directions bound to buttons: with Mod X or Mod Y bound the box coordinates, otherwise full
  // pushes, as on the keyboard. They were saved but never applied here, so a box sending its stick
  // as buttons moved nothing. A device's own analog stick is left alone while none is held.
  if (!apply_box_actions(bind.mask[(size_t)BindAction::ModX] || bind.mask[(size_t)BindAction::ModY], actions, pad, box_state))
    apply_stick_actions(actions, pad.stick_x, pad.stick_y, g_stick_modifier_percent);
  return actions;
}

uint32_t swpro_apply_bindings(int idx, uint16_t buttons, PadState& pad) {
  // A Pro Controller has no analog triggers and arrives with both at 0; the Switch Online GameCube
  // controller's are already in trig_l/trig_r and pass through.
  const PadBindings& bind = g_swpro_bindings[idx];
  const uint32_t actions = button_apply_bindings(pad, pad.trig_l, pad.trig_r,
      [&](int i) { return (bind.mask[i] & buttons) != 0; }, [&](int i) { return (int)bind.level[i]; });
  if (pad.button & kActionPadBit[(size_t)BindAction::L]) pad.trig_l = 255;
  if (pad.button & kActionPadBit[(size_t)BindAction::R]) pad.trig_r = 255;
  return actions;
}

// A box whose layout is known gets it the first time it appears in a slot, as long as that slot
// still has the generic defaults (anything the player changed is kept). vJoy: the b0xx-ahk layout,
// which most B0XX-on-vJoy setups use. "Arduino Leonardo": a HayBox box in DInput mode.
void apply_known_box_layout(int idx) {
  static std::string seen[4];
  const std::string name = hidpad_name(idx);
  if (name == seen[idx]) return;
  seen[idx] = name;
  std::string lower = name;
  for (char& ch : lower) ch = (char)std::tolower((unsigned char)ch);
  const HidBindings generic = default_hid_bindings()[0], before_hat = hid_bindings_before_hat();
  if (std::memcmp(&g_hid_bindings[idx], &generic, sizeof generic) != 0 &&
      std::memcmp(&g_hid_bindings[idx], &before_hat, sizeof before_hat) != 0) return;
  if (lower.find("vjoy") != std::string::npos) {
    g_hid_bindings[idx] = vjoy_b0xx_bindings();
    host::log("hid pad %d: %s, using the B0XX (vJoy) layout", idx + 1, name.c_str());
  } else if (hidpad_frame1_dinput(idx)) {
    g_hid_bindings[idx] = frame1_dinput_bindings();
    host::log("hid pad %d: %s, using the Frame1 DInput layout", idx + 1, name.c_str());
  } else if (lower.find("leonardo") != std::string::npos || lower.find("haybox") != std::string::npos ||
             hidpad_haybox_dinput(idx)) {
    // By name for the Arduino-based boxes; by descriptor for the Pico-based ones (a Frame1, say),
    // which carry no name of their own.
    g_hid_bindings[idx] = haybox_dinput_bindings();
    host::log("hid pad %d: %s, using the B0XX-layout box (HayBox DInput) layout", idx + 1, name.c_str());
  } else if (std::memcmp(&g_hid_bindings[idx], &before_hat, sizeof before_hat) == 0) {
    // Saved by a version whose defaults left the D-pad unbound, and never changed since.
    g_hid_bindings[idx] = generic;
  }
}

// The binding tables themselves are applied in input_bindings.h (apply_actions and the per-family functions beside it) and
// pad_shape.h, where the unit tests reach them.

// The keyboard: a box controller, every key one of its buttons (box_melee.h).
template <class Key> uint32_t keyboard_apply_bindings(PadState& kb, Key key, box::State& box_state) {
  const uint32_t actions = button_apply_bindings(kb, 0, 0,
      [&](int i) { const int vk = g_key_bindings.vk[i]; return vk && key(vk); }, [](int i) { return (int)g_key_bindings.level[i]; });
  if (kb.button & PAD_L) kb.trig_l = 255;
  if (kb.button & PAD_R) kb.trig_r = 255;
  apply_box_actions(true, actions, kb, box_state);   // its stick and C-stick take a box's coordinates
  return actions;
}
// The opposing-direction rule of box mode remembers the last poll.
box::State g_box_keyboard, g_box_hid[4];
}  // namespace
static void g_pad_frame_reset();   // defined with g_pad_frame below (outside the anonymous namespace)
void input_mark_match_start() { g_match_start_retrace.store(retrace_count()); g_pad_frame_reset(); }

bool input_load_script(const char* path) {
  FILE* f = fopen(path, "r");
  if (!f) return false;
  g_script.clear();
  g_script_ports = 1;
  g_script_relative_section = false;
  g_script_loop = 0;
  g_match_start_retrace.store(0);
  g_script_has_scene_wait = false;
  g_script_scene_match_relative = false;
  g_script_match_retrace = false;
  g_scene_wait_major = g_scene_wait_minor = 0;
  g_scene_wait_has_minor = false;
  g_scene_start_retrace.store(0);
  g_match_rt_start = g_match_rt_last = 0;
  g_script_release_after = 0; g_script_release_at = 0;
  char line[256];
  auto next_line = [&] {
    return fgets(line, sizeof line, f) != nullptr;
  };
  while (next_line()) {
    ScriptEntry e{};
    char* p = line;
    if (*p == '#' || *p == '\n' || *p == '\r') continue;
    // `@release N`: N retraces after a match is first seen in progress, the script ends and the
    // real controllers drive every port (a scripted boot into a match, then a person plays).
    if (!strncmp(p, "@release", 8)) { g_script_release_after = (uint32_t)strtoul(p + 8, nullptr, 10); continue; }
    if (!strncmp(p, "@matchrt", 8)) {
      g_script_relative_section = true;
      g_script_scene_match_relative = false;
      g_script_match_retrace = g_script_has_scene_wait;
      continue;
    }
    if (!strncmp(p, "@match", 6)) {
      g_script_relative_section = true;
      g_script_scene_match_relative = g_script_has_scene_wait;
      g_script_match_retrace = false;
      continue;
    }
    if (!strncmp(p, "@loop", 5)) { g_script_loop = (uint32_t)strtoul(p + 5, nullptr, 10); continue; }
    if (!strncmp(p, "@scene", 6)) {
      char* q = p + 6;
      while (*q == ' ' || *q == '\t') ++q;
      g_scene_wait_major = (uint32_t)strtoul(q, &q, 0);
      g_scene_wait_has_minor = (*q == ':');
      if (g_scene_wait_has_minor) g_scene_wait_minor = (uint32_t)strtoul(q + 1, nullptr, 0);
      g_script_has_scene_wait = true;
      g_script_scene_match_relative = false;
      g_script_match_retrace = false;
      g_script_relative_section = true;
      continue;
    }
    e.relative = g_script_relative_section;
    e.scene_match_relative = g_script_scene_match_relative;
    e.match_retrace_relative = g_script_match_retrace;
    e.frame = (uint32_t)strtoul(p, &p, 10);
    while (*p) {
      while (*p == ' ' || *p == '\t') ++p;
      if (!*p || *p == '\n' || *p == '\r' || *p == '#') break;
      char tok[32]; int n = 0;
      while (*p && *p != ' ' && *p != '+' && *p != '\n' && *p != '\r' && n < 31) tok[n++] = *p++;
      tok[n] = 0;
      if (*p == '+') ++p;
      if (!strcmp(tok, "A")) e.buttons |= PAD_A; else if (!strcmp(tok, "B")) e.buttons |= PAD_B;
      else if (!strcmp(tok, "X")) e.buttons |= PAD_X; else if (!strcmp(tok, "Y")) e.buttons |= PAD_Y;
      else if (!strcmp(tok, "Z")) e.buttons |= PAD_Z; else if (!strcmp(tok, "L")) e.buttons |= PAD_L;
      else if (!strcmp(tok, "R")) e.buttons |= PAD_R; else if (!strcmp(tok, "START")) e.buttons |= PAD_START;
      else if (!strncmp(tok, "l=", 2)) e.tl = (uint8_t)std::min(255, std::max(0, atoi(tok + 2)));
      else if (!strncmp(tok, "r=", 2)) e.tr = (uint8_t)std::min(255, std::max(0, atoi(tok + 2)));
      else if (!strcmp(tok, "DU")) e.buttons |= PAD_UP; else if (!strcmp(tok, "DD")) e.buttons |= PAD_DOWN;
      else if (!strcmp(tok, "DL")) e.buttons |= PAD_LEFT; else if (!strcmp(tok, "DR")) e.buttons |= PAD_RIGHT;
      else if (!strncmp(tok, "sx=", 3)) e.sx = (int8_t)atoi(tok + 3); else if (!strncmp(tok, "sy=", 3)) e.sy = (int8_t)atoi(tok + 3);
      else if (!strncmp(tok, "cx=", 3)) e.cx = (int8_t)atoi(tok + 3); else if (!strncmp(tok, "cy=", 3)) e.cy = (int8_t)atoi(tok + 3);
      else if (!strncmp(tok, "p=", 2)) { e.port = atoi(tok + 2) - 1; if (e.port < 0 || e.port > 3) e.port = 0; g_script_ports |= 1u << e.port; }
    }
    g_script.push_back(e);
  }
  if (f) fclose(f);
  return !g_script.empty();
}

// XInputGetState for one slot, without asking Windows about an empty slot on the read: on some
// systems that question takes milliseconds (it enumerates devices), and it used to be asked for
// all four slots on every controller read.
// The empty slots are asked about on a helper thread, never on the thread that runs the game: four
// such questions on every controller read is 20 ms of each 16.7 ms frame on a system where one
// takes 5 ms, and the game then runs in slow motion with crackling sound for a keyboard player.
// MELEE_TEST_XINPUT_SLOW_MS=<n> (tests) makes every question about an empty slot take n ms;
// MELEE_TEST_XINPUT_EVERY_READ=1 (tests) asks on the reading thread on every read, as before.
static std::atomic<bool> g_xinput_present[4];
// Per XInput slot: whether the pad sends a Frame1's grid (input_bindings.h, box_xinput_observe).
// Advanced under g_devices_mutex.
static BoxXInputDetect g_box_xinput[4];
// MELEE_TEST_XINPUT_SCRIPT=<file> (hidden tests): XInput slot 1 plays raw reports from the file
// instead of asking Windows, so a pad's real XInput reports (a Frame1's grid values, an Xbox pad's
// arbitrary ones) go through the real read path; slots 2 to 4 read as empty. Lines:
//   <frame> <buttons hex> <LT> <RT> <LX> <LY> <RX> <RY>
// frame in retraces from the input script's release (`@release N`), or from boot when the script
// has no @release (or there is none), each report held until the next; before the first line the
// pad rests at zero. '#' starts a comment.
struct XInputFeedRow { uint32_t frame; XINPUT_GAMEPAD pad; };
static const std::vector<XInputFeedRow>* xinput_feed() {
  static const std::vector<XInputFeedRow>* feed = [] () -> const std::vector<XInputFeedRow>* {
    const char* path = host::test_env::getenv("MELEE_TEST_XINPUT_SCRIPT");
    if (!path || !*path) return nullptr;
    auto* rows = new std::vector<XInputFeedRow>();
    if (FILE* f = fopen(path, "r")) {
      char line[256];
      while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        unsigned fr = 0, buttons = 0; int lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
        if (sscanf(line, "%u %x %d %d %d %d %d %d", &fr, &buttons, &lt, &rt, &lx, &ly, &rx, &ry) != 8) continue;
        XInputFeedRow r{fr, {}};
        r.pad.wButtons = (WORD)buttons; r.pad.bLeftTrigger = (BYTE)lt; r.pad.bRightTrigger = (BYTE)rt;
        r.pad.sThumbLX = (short)lx; r.pad.sThumbLY = (short)ly; r.pad.sThumbRX = (short)rx; r.pad.sThumbRY = (short)ry;
        rows->push_back(r);
      }
      fclose(f);
    }
    log("input: test XInput feed %s, %zu reports on slot 1", path, rows->size());
    return rows;
  }();
  return feed;
}
static DWORD xinput_ask(int idx, XINPUT_STATE* state) {
  if (const auto* feed = xinput_feed()) {
    if (idx != 0) return ERROR_DEVICE_NOT_CONNECTED;
    const uint32_t now = retrace_count();
    const uint32_t start = g_script_release_after ? g_script_release_at : 1;
    *state = {};
    if (start && now >= start) {
      const uint32_t rel = now - start;
      for (const XInputFeedRow& r : *feed) { if (r.frame > rel) break; state->Gamepad = r.pad; }
      state->dwPacketNumber = rel;
    }
    return ERROR_SUCCESS;
  }
  static const int slow_ms = [] { const char* v = host::test_env::getenv("MELEE_TEST_XINPUT_SLOW_MS"); return v ? std::atoi(v) : 0; }();
  const DWORD result = XInputGetState((DWORD)idx, state) == ERROR_SUCCESS ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
  if (result != ERROR_SUCCESS && slow_ms > 0) {
    perf::Scope wait_cost(perf::Stage::Wait);
    for (const double until = now_seconds() + slow_ms / 1000.0; now_seconds() < until;) YieldProcessor();
  }
  return result;
}
static void xinput_probe_start() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::thread([] {
      bool reported = false;
      for (;;) {
        for (int idx = 0; idx < 4; ++idx) {
          if (g_xinput_present[idx].load(std::memory_order_relaxed)) continue;
          XINPUT_STATE state{};
          const double before = now_seconds();
          const bool present = xinput_ask(idx, &state) == ERROR_SUCCESS;
          const double took = now_seconds() - before;
          if (present) g_xinput_present[idx].store(true, std::memory_order_relaxed);
          else if (took > 0.001 && !reported) {
            reported = true;
            log("input: Windows takes %.1f ms to answer for an empty controller slot on this system; the game thread does not ask", took * 1000.0);
          }
        }
        Sleep(1000);
      }
    }).detach();
  });
}
static bool xinput_state(int idx, XINPUT_STATE* state) {
  static const bool every_read = [] { const char* v = host::test_env::getenv("MELEE_TEST_XINPUT_EVERY_READ"); return v && *v == '1'; }();
  if (every_read) return xinput_ask(idx, state) == ERROR_SUCCESS;
  xinput_probe_start();
  if (!g_xinput_present[idx].load(std::memory_order_relaxed)) return false;
  if (xinput_ask(idx, state) == ERROR_SUCCESS) return true;
  g_xinput_present[idx].store(false, std::memory_order_relaxed);   // unplugged: back to the helper thread
  return false;
}

// The pads an input script delivers at retrace `frame`: port 1 by default, entries with p=N drive
// port N (a port with any entry counts as plugged in). update_state: this is the game's own poll,
// which advances the scene-wait and match-relative bookkeeping; the early-input sampler asks with
// false to see the next retrace's pads without moving anything.
// MELEE_TEST_SCRIPT_PAD_FRAMES=1 (online measurements): a plain @match section counts online game
// frames (the frame whose pad this poll reads, independent of the input delay) instead of retraces. A stalled frame
// polls again without sending a pad, so with retraces every input after a stall landed on a
// different game frame and two runs of the same script played different matches.
static std::atomic<int32_t> g_pad_frame{0};
void input_note_pad_frame(int32_t frame) { g_pad_frame.store(frame, std::memory_order_relaxed); }
static void g_pad_frame_reset() { g_pad_frame.store(0, std::memory_order_relaxed); }
static bool script_pad_frames() {
  static const bool on = [] { const char* v = host::test_env::getenv("MELEE_TEST_SCRIPT_PAD_FRAMES"); return v && *v == '1'; }();
  return on;
}


static void script_pads(uint32_t frame, bool update_state, PadState out[4]) {
  // @scene takes over the same "relative section" that @match uses, but starts counting from
  // the retrace where the requested mode/scene was first observed instead of an online match
  // reaching frame 1. Checked every poll (once per retrace) so the wait is not sensitive to
  // when input_poll happens to be called relative to the scene actually changing.
  uint32_t match_frame = 0;
  if (g_script_has_scene_wait) {
    uint32_t major, minor;
    current_scene(&major, &minor, &match_frame);
    if (!g_scene_start_retrace.load() &&
        major == g_scene_wait_major &&
        (!g_scene_wait_has_minor || minor == g_scene_wait_minor))
      if (update_state) g_scene_start_retrace.store(frame);
  }
  uint32_t start = g_script_has_scene_wait ? g_scene_start_retrace.load() : g_match_start_retrace.load();
  bool use_match_frame = g_script_has_scene_wait && start && match_frame != 0;
  if (update_state) {
    if (match_frame == 0) {
      g_match_rt_start = 0;
    } else if (!g_match_rt_start || match_frame < g_match_rt_last) {
      g_match_rt_start = frame;
    }
    g_match_rt_last = match_frame;
  }
  const uint32_t match_rt = g_match_rt_start ? frame - g_match_rt_start : 0;
  bool in_section = start && frame >= start;
  uint32_t scene_rel = in_section ? frame - start : 0;
  uint32_t rel = use_match_frame ? match_frame : (in_section ? frame - start : 0);
  if (in_section && !g_script_has_scene_wait && script_pad_frames() && g_pad_frame.load(std::memory_order_relaxed) > 0)
    rel = (uint32_t)g_pad_frame.load(std::memory_order_relaxed) + 1;   // the game frame this poll is for
  if (in_section && g_script_loop && (!g_script_has_scene_wait || use_match_frame)) rel %= g_script_loop;
  for (int port = 0; port < 4; ++port) {
    if (port && !(g_script_ports & (1u << port))) continue;
    out[port].err = 0;
    const ScriptEntry* cur = nullptr;
    for (const ScriptEntry& e : g_script) {
      if (e.port != port) continue;
      if (e.relative) {
        if (e.match_retrace_relative) {
          if (g_match_rt_start && e.frame <= match_rt) cur = &e;
        } else if (e.scene_match_relative) {
          if (use_match_frame && e.frame <= rel) cur = &e;
        } else if (g_script_has_scene_wait) {
          if (in_section && e.frame <= scene_rel) cur = &e;
        } else if (in_section && e.frame <= rel) {
          cur = &e;
        }
      } else if (!in_section && e.frame <= frame) cur = &e;
    }
    if (cur) {
      PadState& q = out[port];
      q.button = cur->buttons; q.stick_x = cur->sx; q.stick_y = cur->sy; q.sub_x = cur->cx; q.sub_y = cur->cy;
      // A digital L/R press on hardware bottoms the trigger out, so mirror that when the script
      // did not ask for a specific analog value (light shield needs the explicit l=/r= token).
      q.trig_l = cur->tl ? cur->tl : (uint8_t)((cur->buttons & PAD_L) ? 255 : 0);
      q.trig_r = cur->tr ? cur->tr : (uint8_t)((cur->buttons & PAD_R) ? 255 : 0);
    }
  }
}

// Every controller is read, then each port takes the one that sits there (port_seats.h).
// side_effects: the game's own poll, which seats controllers and keeps what each one read (input_devices); the early-input
// sampler reads with false, under the same lock.
static std::mutex g_devices_mutex;
static PortSeats g_seats;
static DeviceNow g_devices[kDeviceKinds][4];
static std::atomic<bool> g_match_running{false}, g_hold_seats{false};
static PortSource g_last_pressed;
static uint32_t g_presses = 0;
struct Capture { PortSource device; PadRaw rest; bool keys[256]{}; };
static Capture g_capture;   // while g_capturing

uint32_t analog_inputs(DeviceKind kind) {
  switch (kind) {
    case DeviceKind::GCAdapter: return PAD_L | PAD_R;
    case DeviceKind::XInputPad: return kXInputBindLT | kXInputBindRT;
    case DeviceKind::DS4Pad: return DS4_L2 | DS4_R2;
    default: return 0;
  }
}
static constexpr int kTriggerHalf = 140;   // a trigger this far in counts as a press (a seat, a new binding)
static bool half_pressed(uint32_t buttons, uint32_t bit, uint8_t travel) { return travel > kTriggerHalf || (!travel && (buttons & bit)); }
static void raw_of(DeviceNow& d, uint32_t buttons, uint32_t lt, uint32_t rt) {   // d.pad: as the device's reader gave it
  d.raw = {buttons & ~(lt | rt), d.pad.trig_l, d.pad.trig_r, d.pad.stick_x, d.pad.stick_y, d.pad.sub_x, d.pad.sub_y};
  if (half_pressed(buttons, lt, d.pad.trig_l)) d.raw.buttons |= lt;
  if (half_pressed(buttons, rt, d.pad.trig_r)) d.raw.buttons |= rt;
}
static const char* device_kind_name(DeviceKind k) {
  static const char* const names[kDeviceKinds] = {"none", "keyboard", "Xbox controller", "PlayStation controller", "GameCube controller", "Switch controller", "box or other HID pad"};
  return names[(int)k];
}

static void read_devices(PadState out[4], bool side_effects) {
  DeviceNow devices[kDeviceKinds][4];
  auto at = [&](DeviceKind k, int i) -> DeviceNow& { return devices[(int)k][i]; };

  // Whether the game window has focus: without it, input follows the Background input option.
  const bool focused = g_hwnd && window_focused(g_hwnd);
  {
    DeviceNow& d = at(DeviceKind::Keyboard, 0);
    d.here = true;
    // Background input is for controllers: keys typed into another window (chat, a browser) must not
    // reach the game, so the keyboard is only read while the game window has focus.
    // The keys are read as they are now, at the pad read. The window messages are handled by the
    // presentation thread between its frames, up to 2 ms after the press, and a press made in that
    // gap missed the tick. The message rules still hold: Tab stays reserved for matchmaking, and
    // with Alt held the messages decide, since those keys arrive as system keys and never played.
    std::lock_guard<std::mutex> lock(g_keys_mutex);
    const bool live = focused && !(GetAsyncKeyState(VK_MENU) & 0x8000);
    // A menu takes typed text: the keys are letters there, not the layout's buttons (typing_keys.h).
    const bool typed = g_typing.blocks(GetTickCount64(), [&] {
      for (int vk = 8; focused && vk < 255; ++vk) if (GetAsyncKeyState(vk) & 0x8000) return true;
      return false;
    });
    auto key = [&](int vk) {
      vk &= 0xFF;
      if (!focused || typed) return false;
      if (live && vk >= 8 && vk != VK_TAB) return (GetAsyncKeyState(vk) & 0x8000) != 0;
      return g_keys[vk];
    };
    d.actions = keyboard_apply_bindings(d.pad, key, g_box_keyboard);
  }

  for (int idx = 0; idx < 4; ++idx) {
    XINPUT_STATE xs{};
    if (!xinput_state(idx, &xs)) { g_box_xinput[idx] = {}; continue; }
    DeviceNow& d = at(DeviceKind::XInputPad, idx);
    d.here = true;
    auto& g = xs.Gamepad;
    // A Frame1 in XInput mode sends GameCube units on its own grid (box_xinput_observe).
    const int16_t raw_axes[4] = {g.sThumbLX, g.sThumbLY, g.sThumbRX, g.sThumbRY};
    const int8_t was_box = g_box_xinput[idx].state;
    box_xinput_observe(g_box_xinput[idx], raw_axes);
    const BoxXInputDetect det = g_box_xinput[idx];
    if (det.state > 0 && was_box <= 0)
      host::log("xinput pad %d: a box in XInput mode (Frame1): its sticks and triggers read in GameCube units", idx);
    if (det.state > 0) { g.bLeftTrigger = box_xinput_trigger(g.bLeftTrigger); g.bRightTrigger = box_xinput_trigger(g.bRightTrigger); }
    // No deadzone and no trigger floor, as in Dolphin. These used Microsoft's recommended Xbox
    // deadzone, which zeroed both axes whenever both sat inside about 30 of Melee's 80 units: larger
    // than the game's own deadzone, and exactly where a box controller in XInput mode puts some of its
    // modifier coordinates, which then did nothing. The game already ignores a resting stick.
    auto axis = [&det](SHORT v) { return box_xinput_axis(det, v); };
    d.raw = {xinput_binding_buttons(g.wButtons, g.bLeftTrigger, g.bRightTrigger, kTriggerHalf, kTriggerHalf), g.bLeftTrigger, g.bRightTrigger,
             axis(g.sThumbLX), axis(g.sThumbLY), axis(g.sThumbRX), axis(g.sThumbRY)};
    d.actions = xinput_apply_bindings(g_pad_bindings[idx], g.wButtons, g.bLeftTrigger, g.bRightTrigger, kDefaultTriggerClick, kDefaultTriggerClick, d.pad);
    pad_shape(g_pad_bindings[idx], g_pad_shapes[(int)DeviceKind::XInputPad][idx], d.raw, kXInputBindLT, kXInputBindRT, d.actions, d.pad);
  }

  {
    std::lock_guard<std::mutex> lock(g_ds4_mutex);
    for (int idx = 0; idx < 4; ++idx) {
      if (!g_ds4_devices[idx]) continue;
      DeviceNow& d = at(DeviceKind::DS4Pad, idx);
      d.here = true;
      d.pad = g_ds4_pads[idx];
      raw_of(d, g_ds4_buttons[idx], DS4_L2, DS4_R2);
      d.actions = ds4_apply_bindings(g_ds4_bindings[idx], g_ds4_buttons[idx], d.pad);
      pad_shape(g_ds4_bindings[idx], g_pad_shapes[(int)DeviceKind::DS4Pad][idx], d.raw, DS4_L2, DS4_R2, d.actions, d.pad);
    }
  }

  {
    PadState pads[4]{};
    uint16_t buttons[4]{};
    const uint32_t mask = switchpro_poll(pads, buttons);
    for (int idx = 0; idx < 4; ++idx) {
      if (!(mask & (1u << idx))) continue;
      DeviceNow& d = at(DeviceKind::SwitchPro, idx);
      d.here = true;
      d.pad = pads[idx];
      raw_of(d, buttons[idx], 0, 0);
      d.actions = swpro_apply_bindings(idx, buttons[idx], d.pad);
      pad_shape(g_swpro_bindings[idx], g_pad_shapes[(int)DeviceKind::SwitchPro][idx], d.raw, 0, 0, d.actions, d.pad);
    }
  }

  {
    PadState pads[4]{};
    uint32_t buttons[4]{};
    const uint32_t mask = hidpad_poll(pads, buttons);
    for (int idx = 0; idx < 4; ++idx) {
      if (!(mask & (1u << idx))) continue;
      apply_known_box_layout(idx);
      DeviceNow& d = at(DeviceKind::HidPad, idx);
      d.here = true;
      d.pad = pads[idx];
      raw_of(d, buttons[idx], 0, 0);
      d.actions = hid_apply_bindings(idx, buttons[idx], d.pad, g_box_hid[idx]);
    }
  }

  {
    PadState pads[4]{};
    const uint32_t mask = gcadapter_poll(pads, side_effects);
    for (int idx = 0; idx < 4; ++idx) {
      if (!(mask & (1u << idx))) continue;
      DeviceNow& d = at(DeviceKind::GCAdapter, idx);
      d.here = true;
      d.pad = pads[idx];
      raw_of(d, d.pad.button, PAD_L, PAD_R);
      d.actions = gc_apply_bindings(g_gc_bindings[idx], d.pad);
    }
  }

  const bool heard = focused || g_background_input;
  if (side_effects) {
    SeatInput now[kDeviceKinds][4];
    for (int k = 1; k < kDeviceKinds; ++k)
      for (int i = 0; i < 4; ++i) {
        const DeviceNow& d = devices[k][i];
        now[k][i] = {d.here, heard && (k == (int)DeviceKind::Keyboard ? d.actions != 0 : d.raw.buttons != 0)};
      }
    // The launcher's menus are walked with the arrow keys: there the keyboard only takes a port when nobody has one.
    bool taken = false;
    for (const PortSource& p : g_port_sources) taken |= p.kind != DeviceKind::None;
    now[(int)DeviceKind::Keyboard][0].wants = !(taken && g_ui_capture.load());
    const std::array<PortSource, 4> was = g_port_sources;
    g_seats.step(g_port_sources, now, g_match_running.load(std::memory_order_relaxed), g_hold_seats.load(std::memory_order_relaxed));
    for (int k = 1; k < kDeviceKinds; ++k)
      for (int i = 0; i < 4; ++i)
        if (g_seats.pressed({(DeviceKind)k, i})) { g_last_pressed = {(DeviceKind)k, i}; ++g_presses; }
    for (int p = 0; p < 4; ++p)
      if (g_port_sources[p] != was[p])
        host::log("controls: port %d: %s%s", p + 1, device_kind_name(g_port_sources[p].kind),
                  g_port_sources[p].kind == DeviceKind::None || g_port_sources[p].kind == DeviceKind::Keyboard ? "" : (" " + std::to_string(g_port_sources[p].index + 1)).c_str());
    std::copy(&devices[0][0], &devices[0][0] + kDeviceKinds * 4, &g_devices[0][0]);
  }
  for (int port = 0; port < 4; ++port) {
    const PortSource src = g_port_sources[port];
    if (src.kind == DeviceKind::None) continue;
    const DeviceNow& d = devices[(int)src.kind][src.index & 3];
    if (!d.here) continue;
    // Background input off and another window in front, or a press that only took a port or is being
    // listened for: the port stays plugged in but neutral.
    if (heard && !g_seats.muted(src) && !(g_capturing.load(std::memory_order_relaxed) && g_capture.device == src)) out[port] = d.pad;
    else out[port] = {};
    out[port].err = 0;
  }
}

void input_devices(DeviceTable& out, std::array<PortSource, 4>& ports) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  std::copy(&g_devices[0][0], &g_devices[0][0] + kDeviceKinds * 4, &out[0][0]);
  ports = g_port_sources;
  for (int k = 1; k < kDeviceKinds; ++k)
    for (int i = 0; i < 4; ++i) {
      const PortSource d{(DeviceKind)k, i};
      out[k][i].muted = g_seats.muted(d) || (g_capturing.load() && g_capture.device == d);
    }
}
void input_edit(const std::function<void()>& change) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  change();
}
void input_seat(PortSource device, int port) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  g_seats.put(g_port_sources, device, port);
}
void input_hold_seats(bool hold) { g_hold_seats.store(hold); }
void input_set_match(bool running) { g_match_running.store(running, std::memory_order_relaxed); }
PortSource input_take_asking() {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  return g_seats.take_asking();
}
uint32_t input_presses(PortSource& last) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  last = g_last_pressed;
  return g_presses;
}
void input_mute(PortSource device) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  g_seats.mute(device);
}

void input_begin_capture(PortSource device) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  g_capture.device = device;
  g_capture.rest = g_devices[(int)device.kind][device.index & 3].raw;
  { std::lock_guard<std::mutex> keys(g_keys_mutex); std::memcpy(g_capture.keys, g_keys, sizeof g_keys); }
  g_capturing.store(true);
}
void input_cancel_capture() {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  if (g_capturing.exchange(false)) g_seats.mute(g_capture.device);
}
int input_poll_capture(uint32_t& input) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  if (!g_capturing.load()) return 0;
  auto done = [&](int answer, uint32_t value) {
    g_capturing.store(false);
    g_seats.mute(g_capture.device);   // the press being recorded does nothing else
    input = value;
    return answer;
  };
  {
    std::lock_guard<std::mutex> keys(g_keys_mutex);
    if (g_keys[VK_ESCAPE] && !g_capture.keys[VK_ESCAPE]) return done(-1, 0);
    for (int vk = 0; vk < 256; ++vk) {
      if (g_keys[vk] && !g_capture.keys[vk] && g_capture.device.kind == DeviceKind::Keyboard) return done(1, (uint32_t)vk);
      if (!g_keys[vk]) g_capture.keys[vk] = false;
    }
  }
  if (g_capture.device.kind == DeviceKind::Keyboard) return 0;
  const DeviceNow& d = g_devices[(int)g_capture.device.kind][g_capture.device.index & 3];
  if (!d.here) return done(-1, 0);
  // Bit 31 is a hat's Left (HID_HAT_LEFT), so all 32 count.
  if (const uint32_t newly = d.raw.buttons & ~g_capture.rest.buttons) return done(1, newly & ~(newly - 1));
  g_capture.rest.buttons &= d.raw.buttons;   // let go: the next press of it counts
  if (d.raw.buttons == 0 && (g_capture.device.kind == DeviceKind::XInputPad || g_capture.device.kind == DeviceKind::DS4Pad ||
                             g_capture.device.kind == DeviceKind::SwitchPro)) {
    constexpr int kPushed = 76;   // 0.6 of the way
    uint32_t best = 0;
    int most = kPushed;
    for (uint32_t bit = PAD_IN_LS_UP; bit <= PAD_IN_RS_RIGHT; bit <<= 1) {
      const int now = stick_way(bit, d.raw);
      if (now > most && stick_way(bit, g_capture.rest) <= kPushed) { most = now; best = bit; }
      if (now <= kPushed) switch (bit) {   // back from where it was held when listening began
        case PAD_IN_LS_UP: if (g_capture.rest.ly > 0) g_capture.rest.ly = 0; break;
        case PAD_IN_LS_DOWN: if (g_capture.rest.ly < 0) g_capture.rest.ly = 0; break;
        case PAD_IN_LS_RIGHT: if (g_capture.rest.lx > 0) g_capture.rest.lx = 0; break;
        case PAD_IN_LS_LEFT: if (g_capture.rest.lx < 0) g_capture.rest.lx = 0; break;
        case PAD_IN_RS_UP: if (g_capture.rest.ry > 0) g_capture.rest.ry = 0; break;
        case PAD_IN_RS_DOWN: if (g_capture.rest.ry < 0) g_capture.rest.ry = 0; break;
        case PAD_IN_RS_RIGHT: if (g_capture.rest.rx > 0) g_capture.rest.rx = 0; break;
        case PAD_IN_RS_LEFT: if (g_capture.rest.rx < 0) g_capture.rest.rx = 0; break;
      }
    }
    if (best) return done(1, best);
  }
  return 0;
}

static std::atomic<bool> g_shortcuts_held{false};
void input_hold_shortcuts(bool hold) { g_shortcuts_held.store(hold); }

static std::atomic<uint64_t> g_game_polls{0};
uint64_t input_game_polls() { return g_game_polls.load(std::memory_order_acquire); }

static std::atomic<double> g_last_input_change{0.0};
double input_idle_seconds() {
  const double at = g_last_input_change.load(std::memory_order_relaxed);
  return at > 0 ? now_seconds() - at : 0.0;   // nothing read yet: not idle
}

void input_poll(PadState out[4]) {
  g_game_polls.fetch_add(1, std::memory_order_acq_rel);
  early_input::note_poll();   // before the read: a change after this point is the next frame's
  perf::Scope work_cost(perf::Stage::Input);
  struct InputCost { double start = now_seconds(); ~InputCost() { sim_cost_add(SIM_INPUT, now_seconds() - start); } } input_cost;
  struct UiSnapshot {
    PadState* pads; bool gamecube = false;
    ~UiSnapshot() {
      std::lock_guard<std::mutex> lock(g_ui_pad_mutex);
      // The idle clock (input_idle_seconds): any button, or a stick or trigger moved past the noise.
      {
        static PadState last[4] = {};
        bool moved = false;
        auto differs = [](int a, int b, int by) { return a - b > by || b - a > by; };
        for (int i = 0; i < 4; ++i) {
          const PadState& p = pads[i];
          if (p.err != 0) continue;
          moved |= p.button != last[i].button || differs(p.stick_x, last[i].stick_x, 12) || differs(p.stick_y, last[i].stick_y, 12) ||
                   differs(p.sub_x, last[i].sub_x, 12) || differs(p.sub_y, last[i].sub_y, 12) || differs(p.trig_l, last[i].trig_l, 40) ||
                   differs(p.trig_r, last[i].trig_r, 40);
          last[i] = p;
        }
        if (moved) g_last_input_change.store(now_seconds(), std::memory_order_relaxed);
      }
      g_ui_pad = pads[0];
      g_ui_gamecube = gamecube;
      g_ui_has_pad = false;
      for (int i = 0; i < 4; ++i) {
        g_ui_pads[i] = pads[i];
        if (pads[i].err == 0) g_ui_has_pad = true;
      }
      // The in-game menu's buttons, as the ports read them: asked for once each time they come
      // to be held together.
      const bool shortcuts = !g_shortcuts_held.load(std::memory_order_relaxed);
      if (const uint16_t menu = g_menu_buttons.load(std::memory_order_relaxed); menu && shortcuts) {
        bool all = false;
        for (int i = 0; i < 4; ++i) all |= pads[i].err == 0 && (pads[i].button & menu) == menu;
        if (all && !g_menu_buttons_held) g_menu_request.store(true);
        g_menu_buttons_held = all;
      }
      // The clip buttons: pressed marks the moment; let go confirms it, unless the menu buttons came
      // to be held meanwhile (they may share buttons, D-pad Down by default).
      if (const uint16_t clip = g_clip_buttons.load(std::memory_order_relaxed); clip && shortcuts) {
        bool all = false;
        for (int i = 0; i < 4; ++i) all |= pads[i].err == 0 && (pads[i].button & clip) == clip;
        if (all && !g_clip_held) { g_clip_events.fetch_or(1); g_clip_spoiled = false; }
        if (all && g_menu_buttons_held) g_clip_spoiled = true;
        if (!all && g_clip_held) g_clip_events.fetch_or(g_clip_spoiled ? 4u : 2u);
        g_clip_held = all;
      }
      if (g_hold_until_release.load(std::memory_order_relaxed)) {
        bool any = false;
        for (int i = 0; i < 4; ++i) any |= pads[i].err == 0 && pads[i].button != 0;
        if (!any) g_hold_until_release.store(false);
        else for (int i = 0; i < 4; ++i) pads[i].button = 0;
      }
      if (const uint16_t withheld = g_ui_withheld.load(std::memory_order_relaxed))
        for (int i = 0; i < 4; ++i) pads[i].button &= static_cast<uint16_t>(~withheld);
      if (g_ui_capture.load()) {
        // UI capture is global, not player-one-only. Keeping ports 2-4 live made menu navigation
        // leak into Training and, during handoff, into the first online gameplay inputs.
        for (int i = 0; i < 4; ++i) {
          const int8_t err = pads[i].err;
          pads[i] = {};
          pads[i].err = err;
        }
      }
    }
  } ui{out};
  if (TickTiming& tick = tick_timing(); tick.pad == 0) tick.pad = now_seconds();
  for (int i = 0; i < 4; ++i) { std::memset(&out[i], 0, sizeof out[i]); out[i].err = -1; }
  if (!g_script.empty() && g_script_release_after) {
    uint32_t major, minor, match_frame;
    current_scene(&major, &minor, &match_frame);
    if (!g_script_release_at && match_frame > 1) g_script_release_at = retrace_count() + g_script_release_after;
    if (g_script_release_at && retrace_count() >= g_script_release_at) { g_script.clear(); log("script: released, controllers live"); }
  }
  if (input_script_active()) {
    script_pads(retrace_count(), true, out);
    { std::lock_guard<std::mutex> lock(g_last_pads_mutex); for (int p = 0; p < 4; ++p) g_last_pads[p] = out[p]; }
    return;
  }
  {
    std::lock_guard<std::mutex> devices(g_devices_mutex);
    read_devices(out, true);
    for (const DeviceNow& d : g_devices[(int)DeviceKind::GCAdapter]) ui.gamecube |= d.here;
  }
  { std::lock_guard<std::mutex> lock(g_last_pads_mutex); for (int port = 0; port < 4; ++port) g_last_pads[port] = out[port]; }
  // MELEE_TEST_PAD_TRACE=<file> (tests only, hidden runs): one line each time a port's input changes,
  // as the game will read it, so a test that drives a controller can check every press arrived.
  if (options.no_gc_adapter) {
    static FILE* trace = [] { const char* p = host::test_env::getenv("MELEE_TEST_PAD_TRACE"); return p && *p ? std::fopen(p, "w") : nullptr; }();
    static PadState last[4] = {};
    if (trace)
      for (int port = 0; port < 4; ++port) {
        const PadState& p = out[port];
        if (!std::memcmp(&p, &last[port], sizeof p)) continue;
        last[port] = p;
        std::fprintf(trace, "%u port %d err %d button %04X stick %d %d cstick %d %d trig %u %u\n", retrace_count(), port + 1,
                     p.err, p.button, p.stick_x, p.stick_y, p.sub_x, p.sub_y, p.trig_l, p.trig_r);
        std::fflush(trace);
      }
  }
}

void input_typing(bool on) {
  std::lock_guard<std::mutex> lock(g_keys_mutex);
  g_typing.typing(on, GetTickCount64());
  if (!on) return;   // a key held while typing is activity too, though no controller changes (input_idle_seconds)
  for (int vk = 8; vk < 255; ++vk) if (g_keys[vk]) { g_last_input_change = now_seconds(); break; }
}
bool input_typing_held() {
  std::lock_guard<std::mutex> lock(g_keys_mutex);
  return g_typing.held();
}
bool input_caps_lock() { return g_caps; }

void input_read_devices(PadState out[4]) {
  std::lock_guard<std::mutex> devices(g_devices_mutex);
  read_devices(out, false);
}

bool input_script_active() {
  return !g_script.empty();
}

void input_script_peek(uint32_t retrace, PadState out[4]) {
  for (int i = 0; i < 4; ++i) { std::memset(&out[i], 0, sizeof out[i]); out[i].err = -1; }
  if (input_script_active()) script_pads(retrace, false, out);
}

std::atomic<bool> g_rumble_enabled{true};
bool g_background_input = true;

namespace {
// Serialize motor commands with the all-off action. A motor-on request that began before
// the Controls switch changed must not land after the all-off command.
std::mutex g_rumble_mutex;
// An Xbox pad's motors: both at full while the game asks for rumble, off otherwise. Only written
// when the state changes, and never on the caller's thread: XInputSetState is a call into the
// driver that can take milliseconds (longer on a wireless pad), and the caller is the game thread
// in the middle of a frame, most often on a hit. A writer thread sends the newest state, the way
// the GameCube adapter's rumble has always been sent.
std::mutex g_xrumble_mutex;
std::condition_variable g_xrumble_wake, g_xrumble_done;
bool g_xrumble_wanted[4] = {}, g_xrumble_applied[4] = {};
bool g_xrumble_started = false;
void xinput_rumble_writer() {
  std::unique_lock<std::mutex> lock(g_xrumble_mutex);
  for (;;) {
    int index = -1;
    for (int i = 0; i < 4 && index < 0; ++i) if (g_xrumble_wanted[i] != g_xrumble_applied[i]) index = i;
    if (index < 0) { g_xrumble_done.notify_all(); g_xrumble_wake.wait(lock); continue; }
    const bool on = g_xrumble_wanted[index];
    lock.unlock();
    XINPUT_VIBRATION v{};
    v.wLeftMotorSpeed = v.wRightMotorSpeed = on ? 65535 : 0;
    const auto began = std::chrono::steady_clock::now();
    XInputSetState((DWORD)index, &v);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    // Said once, with the figure: it tells from a player's log whether their pad is a slow one.
    static bool told = false;
    if (ms > 4.0 && !told) { told = true; log("rumble: the Xbox controller took %.1f ms to take a rumble command (sent off the game thread)", ms); }
    lock.lock();
    g_xrumble_applied[index] = on;
  }
}
void xinput_rumble(int index, bool on) {
  if (index < 0 || index > 3) return;
  std::lock_guard<std::mutex> lock(g_xrumble_mutex);
  if (g_xrumble_wanted[index] == on) return;
  g_xrumble_wanted[index] = on;
  if (!g_xrumble_started) { g_xrumble_started = true; std::thread(xinput_rumble_writer).detach(); }
  g_xrumble_wake.notify_one();
}
// For the all-off action: the motors must be off before the caller goes on (it runs when the game
// is closing or the Controls switch turns rumble off). Bounded, so a stuck driver cannot hold it.
void xinput_rumble_settle() {
  std::unique_lock<std::mutex> lock(g_xrumble_mutex);
  if (!g_xrumble_started) return;
  perf::Scope wait_cost(perf::Stage::Wait);
  g_xrumble_done.wait_for(lock, std::chrono::milliseconds(200), [] {
    for (int i = 0; i < 4; ++i) if (g_xrumble_wanted[i] != g_xrumble_applied[i]) return false;
    return true;
  });
}
// The first rumble each port asks for, and where it went: players report "rumble does not work"
// without saying which controller, and this line answers that from their log.
void log_first_rumble(int game_port, const char* where) {
  static bool logged[5] = {};
  const int i = game_port < 0 ? 4 : game_port;
  if (logged[i]) return;
  logged[i] = true;
  log("rumble: %s%d -> %s%s", game_port < 0 ? "local player" : "port ", game_port < 0 ? 0 : game_port + 1, where,
      g_rumble_enabled.load() ? "" : " (switched off in Controls)");
}
}  // namespace

void input_rumble(int game_port, bool on) {
  if (game_port < 0 || game_port > 3) return;
  std::lock_guard<std::mutex> lock(g_rumble_mutex);
  if (!g_rumble_enabled.load()) on = false;
  const PortSource& src = g_port_sources[game_port];   // where the input came from, fallback included
  const bool valid = src.index >= 0 && src.index < 4;
  if (src.kind == DeviceKind::GCAdapter && valid) { gcadapter_rumble(src.index, on); if (on) log_first_rumble(game_port, "GameCube adapter"); }
  else if (src.kind == DeviceKind::XInputPad && valid) { xinput_rumble(src.index, on); if (on) log_first_rumble(game_port, "Xbox controller"); }
  else if (on) log_first_rumble(game_port, "a controller without rumble support (keyboard, PlayStation, Switch or box)");
}

void input_rumble_local(bool on) {
  std::lock_guard<std::mutex> lock(g_rumble_mutex);
  if (!g_rumble_enabled.load()) on = false;
  // Online the match's slot is not the socket the controller is in, so the caller cannot name a
  // port: it only knows the rumble was meant for the local player. Rumble the one controller that
  // is actually feeding a port, not every device on the machine.
  //
  // This used to poll the adapter and XInput and buzz everything connected, which meant a player
  // on port 3 in a Direct match felt their port 1 controller go off as well, and anyone with a
  // second pad plugged in felt it on both. g_port_sources already records which device feeds each
  // port, with the same fallback the offline path in input_rumble() uses, so the local player's
  // controller is the first port that has a real one behind it.
  for (int port = 0; port < 4; ++port) {
    const PortSource& src = g_port_sources[port];
    const bool valid = src.index >= 0 && src.index < 4;
    if (!valid) continue;
    if (src.kind == DeviceKind::GCAdapter) {
      gcadapter_rumble(src.index, on);
      if (on) log_first_rumble(-1, "GameCube adapter");
      return;
    }
    if (src.kind == DeviceKind::XInputPad) {
      xinput_rumble(src.index, on);
      if (on) log_first_rumble(-1, "Xbox controller");
      return;
    }
  }
  if (on) log_first_rumble(-1, "a controller without rumble support (keyboard, PlayStation, Switch or box)");
}

void input_stop_all_rumble() {
  std::lock_guard<std::mutex> lock(g_rumble_mutex);
  for (int index = 0; index < 4; ++index) {
    gcadapter_rumble(index, false);
    xinput_rumble(index, false);
  }
  xinput_rumble_settle();
}

void input_last_pads(PadState out[4]) {
  std::lock_guard<std::mutex> lock(g_last_pads_mutex);
  for (int port = 0; port < 4; ++port) out[port] = g_last_pads[port];
}

// Input suggestions (Slippi Online), from the adapter read thread. What read_devices and PADRead
// would make of this report for the adapter port: its origin, bindings and controller options, the
// buttons the launcher withholds, then the rest clamp the game applies before sending (section 2 of
// TriggerSendInput.asm). The device lock is only tried: the adapter thread never waits behind the
// game's own read, and a report skipped here is followed by another within a millisecond or two.
bool input_suggestion_pad(int adapter_port, const uint8_t report[37], uint8_t out[8]) {
  if (adapter_port < 0 || adapter_port > 3 || g_ui_capture.load()) return false;
  if (!(g_hwnd && window_focused(g_hwnd)) && !g_background_input) return false;
  PadState p{};
  if (!gcadapter_convert(adapter_port, report, p)) return false;
  {
    std::unique_lock<std::mutex> devices(g_devices_mutex, std::try_to_lock);
    if (!devices.owns_lock()) return false;
    if (g_seats.muted({DeviceKind::GCAdapter, adapter_port})) return false;
    gc_apply_bindings(g_gc_bindings[adapter_port], p);
  }
  p.button &= static_cast<uint16_t>(~g_ui_withheld.load(std::memory_order_relaxed));
  auto rest = [](int8_t& x, int8_t& y) { if (x >= -2 && x <= 2 && y >= -2 && y <= 2) { x = 0; y = 0; } };
  int8_t sx = p.stick_x, sy = p.stick_y, cx = p.sub_x, cy = p.sub_y;
  rest(sx, sy);
  rest(cx, cy);
  const uint8_t bytes[8] = {(uint8_t)(p.button >> 8), (uint8_t)p.button, (uint8_t)sx, (uint8_t)sy, (uint8_t)cx, (uint8_t)cy, p.trig_l, p.trig_r};
  std::memcpy(out, bytes, 8);
  return true;
}

int input_port_adapter(int game_port) {
  if (game_port < 0 || game_port > 3) return -1;
  std::lock_guard<std::mutex> devices(g_devices_mutex);
  const PortSource& src = g_port_sources[game_port];
  return src.kind == DeviceKind::GCAdapter && src.index >= 0 && src.index < 4 ? src.index : -1;
}

void input_set_menu_buttons(uint16_t mask) { g_menu_buttons.store(mask); }
bool input_take_menu_request() { return g_menu_request.exchange(false); }
void input_request_menu() { g_menu_request.store(true); }
void input_hold_until_release() { g_hold_until_release.store(true); }
void input_set_clip_buttons(uint16_t mask) { g_clip_buttons.store(mask); }
uint32_t input_take_clip_events() { return g_clip_events.exchange(0); }

}  // namespace host
