// Host window services.
#pragma once
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

namespace host {
using MessageCallback = std::function<bool(void*, uint32_t, uintptr_t, intptr_t)>;
void window_set_message_callback(MessageCallback cb);
void window_input_capture(bool capture);
// The pointer shown over the game while its buttons still go to the game (the spectate window's timeline).
void window_show_pointer(bool show);
// The mouse on the game's 640x480 picture (aspect: how the picture is shown, gx::g_picture_aspect), and its button.
// False: not over it, or another window has the focus.
bool window_pointer(float aspect, float* x, float* y, bool* down);
// GameCube buttons held back from the game while the overlay uses them (0: none). The overlay still
// reads them through window_ui_pads.
void window_withhold_buttons(uint16_t mask);
struct PadState;
bool window_ui_gamecube_pad(PadState& pad);
// Last routed state for every in-game port, captured before UI input suppression. This lets an
// overlay follow the controller port selected in Training instead of assuming port 1.
bool window_ui_pads(PadState pads[4]);
using ResizeCallback = std::function<void(int, int)>;
void* window_create(int w, int h, const wchar_t* title, bool visible = true);
// Linux: the next window_create makes a Vulkan window instead of an OpenGL one (SDL allows one
// kind per window). Windows draws either way into the same window, so it ignores this.
void window_prefer_vulkan(bool on);
void window_set_resize_callback(ResizeCallback cb);
// For a window that scales its own contents with the monitor. While a callback is set, a move to a monitor with another DPI calls it with the new DPI and then
// resizes the window to the rectangle Windows suggests. Without one the message is left alone, so
// the game window keeps its size in pixels wherever it is dragged.
using DpiCallback = std::function<void(int)>;
void window_set_dpi_callback(DpiCallback cb);
void window_pump();
// The files dropped on the game's window since last asked, as UTF-8 paths (at most 64 kept). Any thread.
std::vector<std::string> window_take_dropped();
// Answers only the messages other threads sent to the window (SendMessage), queued ones stay: for a
// wait on the game's thread that another thread's window call may be waiting on (gx::sync).
void window_answer_sent();
void window_set_fullscreen(bool enabled);
bool window_is_fullscreen();
// Resize the client area. Ignored while the window is fullscreen (there the client area is the
// monitor) and clamped to the monitor.
void window_set_client_size(int w, int h);
// The picture's width:height in a window (the renderer's, every frame; 0 = any shape, e.g. Stretch or
// CRT mode). While windowed, not maximized, the client area keeps it: resizes asked for, drags of the
// edges, and coming back from fullscreen, so the picture fills it with no bars.
void window_set_aspect(float aspect);
bool window_take_fullscreen_toggle();   // true once per Alt+Enter press in the game window
// True once each time the game window comes back to the front: exclusive fullscreen, which Windows
// leaves on Alt+Tab, is entered again then.
bool window_take_activation();
bool window_take_escape();              // true once per Esc press (auto-repeat ignored)
double window_refresh_rate();
void window_destroy();
void window_set_title(const wchar_t* title);
// Start of every window title: the game and the build's version, so the title bar and any
// screenshot of it say which build is playing. main() sets it once before the window opens.
inline std::wstring& window_title_base() { static std::wstring base = L"Melee"; return base; }
// A small progress panel over the game window for startup work that holds the first frame back
// (compiling the pipeline cache on the first launch of a new version). Call from the thread that
// owns the game window; nothing is shown for a hidden window.
void loading_show(const wchar_t* what, size_t done, size_t total);
void loading_close();
bool window_closed();
void window_client_size(int* w, int* h);
// Scripted input: text file with lines "FRAME BUTTON+BUTTON [sx=N] [sy=N] [cx=N] [cy=N]"; state holds
// until the next line. Buttons: A B X Y Z L R START DU DD DL DR. A line with only a frame releases all.
bool input_load_script(const char* path);
void input_mark_match_start();   // online match reached frame 1: `@match` script sections begin now
}  // namespace host
