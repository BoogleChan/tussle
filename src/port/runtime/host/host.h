// Host services used by the recompiled guest and the HLE layer.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>
#include <filesystem>
#include "ppc.h"
#include "state_digest.h"
#include "tick_timing.h"

namespace host {

struct Options {
  std::string iso;
  std::string state_trace;        // optional per-retrace CPU/RAM/ARAM verification CSV
  std::string state_digest;       // per-retrace gameplay state shared with the source build
  std::string log_file;           // console log copy (default melee_port.log in the working directory)
  uint32_t frames = 0;           // stop after N retraces (0 = run until exit)
  bool fast = false;             // no real-time pacing
  bool trace_calls = false;      // log HLE calls
  bool quiet = false;
  uint64_t time_base = 0;        // preset timebase (0 = derive from wall clock like Dolphin)
  uint32_t rng_seed = 0;         // --rng-seed: force HSD_RandSeedPtr when a VS match starts (0 = off, game picks its own)
  bool rng_seed_set = false;
  int volume = 0;                // audio output volume percent (0 = muted, the development default)
  double hang_watch = 0.0;       // seconds without a retrace before the guest is declared hung (0 = off)
  std::string sys_dir = "port/slippi_sys";   // Slippi Sys folder (code tables, GameFiles served over the EXI device)
  std::string replay_dir = "replays";        // where .slp recordings are written
  std::string card_dir = "User/GC/CardA";    // memory card slot A as a folder of .gci files
  std::string audio_dump;        // optional WAV file receiving everything the AI DMA plays
  std::string input_log;         // --input-log: CSV of every PADRead (retrace, port, buttons, sticks, triggers)
  bool no_gc_adapter = false;    // hidden/headless runs: never open the GameCube adapter (WinUSB is exclusive; a test run would take it from the player)
};

extern Options options;
extern uint8_t* ram;             // guest RAM (MEM1)
extern uint32_t ram_size;        // its size in bytes: 24 MB, the console's, unless a build gives the game more
extern uint8_t* aram;            // 16 MB audio RAM (host side)
extern ppc::Context* cpu;

// ---- logging ----
void log(const char* fmt, ...);
// One log line on the processor and power: name, rated and current clock, AC or battery, power plan.
std::string cpu_power_line(const char* when);
void log_guest_text(const char* data, size_t len);  // OSReport output
void log_flush();   // writes every queued log line now (log() hands lines to a writer thread)
void log_memory();  // one line: this process's size and the memory Windows has left
[[noreturn]] void die(const char* fmt, ...);
// The body of a worker thread whose work the game can do without (a song, a video background, a
// texture, a thumbnail, a file cache warm-up). An exception left a thread function and stopped the
// whole game: a 0.8.99 report ran out of memory late in a session and the music thread's allocation
// for the next song took the match down ("bad allocation"). Here it ends only that piece of work.
template <class Body> void optional_work(const char* what, Body&& body) noexcept {
  try {
    body();
  } catch (const std::bad_alloc&) {
    log("%s: not enough memory; skipped", what);
  } catch (const std::exception& e) {
    log("%s: stopped (%s)", what, e.what());
  } catch (...) {
    log("%s: stopped", what);
  }
}
// Ends the process now, with everything of ours already saved, without running DLL unload code
// (see end_process in host.cpp for why).
[[noreturn]] void end_process(int code);
// A file being written on a thread of its own (a match's replay, so the game does not wait on the
// disk at GAME!). end_process waits for these first, up to 20 s, so quitting right after a match
// still keeps the file. wait_file_writes waits for them without ending anything.
void file_write_begin();
void file_write_end();
void wait_file_writes(unsigned max_ms = 20000);
// The game is ending on purpose (end_process). From here an exception
// nobody catches on some other thread (a driver's or an overlay's, tearing down) ends the process
// quietly instead of reporting a crash.
void set_process_ending();
bool process_ending();
// Called by die() with its message before the process exits, so a fatal error leaves the same crash
// report as an exception (the app registers it; the launcher offers that report).
void set_die_hook(void (*hook)(const char* message));
void set_after_guest_call(void (*hook)(uint32_t addr));   // diagnostics: after each host-delivered guest callback
// Hidden Static runs only, MELEE_TRACE_GUEST_HEAP=1: observe the known retail allocation assert.
// Env off installs no hooks and reads no heap metadata. Allocation behavior is unchanged.
void install_guest_heap_trace();
const char* symbol_name(uint32_t addr);

// ---- guest memory (host side, big-endian) ----
uint32_t rd32(uint32_t addr);
uint16_t rd16(uint32_t addr);
uint8_t rd8(uint32_t addr);
void wr32(uint32_t addr, uint32_t v);
void wr16(uint32_t addr, uint16_t v);
void wr8(uint32_t addr, uint8_t v);
uint8_t* ptr(uint32_t addr, uint32_t bytes = 1); // checks the complete RAM span
// The same lookup without dying: nullptr when the span is not the game's memory.
uint8_t* try_ptr(uint32_t addr, uint32_t bytes = 1);
void mark_ram_write(uint32_t addr, uint32_t bytes); // direct HLE/DMA write invalidation for renderer snapshots
std::string cstr(uint32_t addr, size_t max = 256);

// ---- disc ----
struct DiscFile { uint32_t offset, size; };
bool disc_open(const std::string& path);
void disc_prefetch_wait();  // finish background file-cache warming before starting simulation/audio
bool disc_read(uint32_t offset, void* dst, uint32_t size);
// Cosmetics > Audio > Sound effects: bytes laid over what disc_read gives, by where they are on the disc (the player's
// own sounds in the place of a bank's samples; runtime/cosmetics_audio/sfx.h). The file's size never changes. Sorted
// by place here; an empty list takes them away. disc_read_plain: the disc as it is, without them. Any thread.
struct DiscPatch { uint32_t at = 0; std::vector<uint8_t> bytes; };
void set_disc_overlay(std::vector<DiscPatch> patches);
bool disc_read_plain(uint32_t offset, void* dst, uint32_t size);
// Parts of the disc kept in memory (sorted by place, none over another), or nullptr: a read that lies in one of them is
// a copy, and waits for no other thread's read (hle/select_files.h). Any thread.
void set_disc_kept(std::shared_ptr<const std::vector<DiscPatch>> parts);
bool disc_kept(uint32_t offset, uint32_t size);
bool disc_settled();                               // the disc is open, and its files are not being copied right now
void disc_image(uint64_t* size, uint64_t* time);   // the image it is read from: its size and when it was written
std::filesystem::path beside_program(const char* name);
// Bytes of the disc's main.dol by console address (data the game keeps in its executable, such as
// the text font). False when the address is not in the DOL's sections.
bool dol_data_read(uint32_t address, void* dst, uint32_t size);
// File-relative read used by DVDFileInfo calls: the file's FST start plus the offset into it.
bool disc_read_file(uint32_t vanilla_file_start, uint32_t file_offset, void* dst, uint32_t size);
uint32_t disc_fst_offset();
uint32_t disc_fst_size();
uint32_t disc_fst_addr();   // the file table as boot placed it (repairs the low-memory pointer when it was overwritten)
uint32_t disc_fst_max_size();
// `name`: a file's own name, the first of that name on the disc; or, with a '/' in it, its whole path ("audio/us/fox.ssm").
bool disc_find_file(const std::string& name, uint32_t* offset, uint32_t* size);
// DiscFiles\training_ce once Training CE's art files are built there (training_ce_files.h); empty
// when they are not (no extracted files, or not a Melee NTSC 1.02 disc). Ready after disc_prefetch_wait.
std::filesystem::path training_ce_folder();

// ---- boot ----
void boot_setup();               // low memory, FST placement, DOL load, registers
bool disc_has_vanilla_dol();     // the disc's main.dol is retail NTSC 1.02 (modded discs are not)
void init_state_digest();
// The Source Port (app/source): the game library's image, and its retrace callback, which the
// retrace calls in place of the recomp's VI interrupt. Null and 0 on the recomp.
extern uint8_t* game_image;
extern uint32_t game_image_size;
extern void (*native_retrace)();
// The Source Port's scene (GameRouting's mode and state, the VS match's frame count), read from the
// game library: its globals are in its own image, not at the console addresses current_scene reads.
extern void (*native_scene)(uint32_t* major, uint32_t* minor, uint32_t* match_frame);

// ---- events (interrupt delivery at guest wait points) ----
using Completion = std::function<void()>;
void post_completion(Completion fn);   // callback delivered at the next wait point
void set_pe_finish_pending();
void set_pe_token_pending(uint16_t token);
void wait_event();                     // one OSSleepThread step
void pump_completions();               // deliver queued callbacks now (from HLE entry points)
void retrace();                        // one VI retrace: time, alarms, VI interrupt
bool retrace_due();                    // the timebase has reached the next retrace boundary
uint64_t next_retrace_tb();            // timebase of the next retrace boundary
// The game's current mode/scene (GameRouting::curr_mode, curr_state_id) and the match frame. Used
// by an @scene script directive to align input to a game point instead of an absolute retrace.
// Safe to call every retrace.
void current_scene(uint32_t* major, uint32_t* minor, uint32_t* match_frame);
void deliver_interrupt(uint32_t number);
bool exit_requested();
void request_exit(int code);
// Called at every retrace on the simulation thread, between two game frames (the in-game menu runs
// there while the game waits). Its time does not count as the frame's.
void set_pause_hook(std::function<void()> hook);
// The player closed the window or chose Quit. While a replay is on screen and has not reached its
// end the exit code is kViewerClosedExit, so the launcher's replay queue stops instead of starting
// the next replay; in every other case it is 0, as before.
constexpr int kViewerClosedExit = 4;
void request_user_exit();
void set_replay_viewing(bool on);
// Relaunch this executable with the same command line, then shut down the way request_exit does,
// so the replay is finalised and the pipeline cache written before the new process takes over.
// Used for settings a running device cannot adopt, the graphics backend being the one that
// matters today.
void request_restart();
int exit_code();
uint32_t retrace_count();
// Frame id read by the optional sampling profiler. It is atomic because the
// profiler reads it from its sampling thread while the simulation advances it.
uint32_t profiler_frame_id();
const std::vector<uint32_t>& slow_sim_frames();

// ---- simulation-thread cost accounting (per retrace; logged when a frame exceeds 20 ms) ----
enum SimCost { SIM_DVD, SIM_AX, SIM_JUKEBOX, SIM_EXI, SIM_SNAPSHOT, SIM_QUEUE, SIM_OBSERVE, SIM_RECORD, SIM_DECODE,
               // Where a frame's time goes besides work: reading the controllers, the frame's own timed waits
               // (the audio steps), and how far past their deadlines those waits returned.
               SIM_INPUT, SIM_WAIT, SIM_LATE, SIM_COST_COUNT };
void sim_cost_add(int slot, double seconds);
double last_sim_frame_ms();            // wall time of the most recent simulation interval (in-frame waits included)
void report_sim_work();                // once, at orderly quit; completed intervals only
double last_sim_frame_work_ms();       // the same frame without its in-frame pacing waits: the thread's own work            // work time of the most recent simulation frame (sleep excluded)
bool last_sim_frame_late();          // the most recent frame finished after its 60 Hz deadline (the pacer had nothing to wait)
double recent_sim_frame_work_ms();   // what 19 of 20 of the last 120 frames' work needed (menus included); any thread
bool recent_sim_frames_steady();     // at least 60 frames seen and at most 1 in 20 of the last 120 missed its 60 Hz place
// Waits until `seconds` after the current frame's start on the 60 Hz schedule (the online late
// controller read, host/late_read.h). Returns the seconds actually waited.
double tick_hold(double seconds);

// ---- time ----
constexpr uint64_t TB_HZ = 40500000ull;   // bus clock / 4
constexpr uint64_t TB_PER_FRAME = TB_HZ / 60;
void advance_time(uint64_t ticks);
// Idle-wait pacing: waits until the real time of console time `tb` inside the frame now running
// (the frame started at its tick deadline; the coming retrace is one frame later on both clocks),
// then advances the timebase to `tb`. False, without waiting, when `tb` is not before the coming
// retrace or when running unpaced (--fast).
bool wait_until_console_time(uint64_t tb);
void install_audio_pacing();
void report_heap_panic(ppc::Context& c);   // OSPanic at lbmemory.c:233: logs the heap that had no room and the title demo's draw
void report_object_memory();   // OSPanic at memory.c:52: one line per object heap (size, free, largest free piece)
void install_console_clock();  // OSGetTime carries the date (see os_get_time_dated)
// Slippi's two-way code lines (unlock all, the offline results screen), once per controller read.
void apply_code_switches();
uint64_t console_epoch_ticks(); // the console clock at start: ticks since 2000-01-01, local time
void note_frame_submitted();   // the game handed over the frame's picture; until the retrace it only waits
// Retrace pacing multiplier (Slippi Online nudges it by up to 1% to keep peers in step).
void set_emulation_speed(double speed);
double emulation_speed();
// CRT mode (app/crt_mode.cpp, frame delay): when a pacer is set, each frame starts when the pacer
// returns (it waits for the planned point on the CRT's beam) instead of on the host's own clock, and
// the game runs at the display's measured rate, which no speed request changes.
struct FramePacer {
  virtual ~FramePacer() = default;
  virtual void begin_frame() = 0;          // waits until the frame should start; input is read next
  virtual double period_s() const = 0;     // the display's refresh period
};
void set_frame_pacer(FramePacer* pacer);
FramePacer* frame_pacer();
// Runs first in end_process: puts back what must not outlive the program (the CRT's desktop mode).
// The function must not allocate or take locks.
void set_exit_hook(void (*hook)());
// Host steady-clock seconds of the current simulation frame's retrace (the scheduled deadline when
// paced, wall time when --fast). Sub-frame presentation measures its phase from this.
double frame_time();
double now_seconds();
// Seconds a short timed sleep wakes late by on this system, as last measured (0 on a healthy one).
// A wait that must end on time sleeps only when it has that much room, and spins otherwise.
double sleep_slack();
// Game frames a second over the last second (the render thread measures it; 0 paused or not known). The
// FPS counter shows it beside the presented rate when the game runs slower than 60 Hz.
void set_game_rate(double hz);
double game_rate();
bool latency_trace_enabled();
TickTiming& tick_timing();
// Per-draw scopes run tens of thousands of times a frame, so they read the CPU time stamp counter
// (one instruction) instead of QueryPerformanceCounter; tsc_seconds is calibrated once at startup.
extern const double tsc_seconds;
struct SimCostScope { int slot; uint64_t t0; explicit SimCostScope(int s) : slot(s), t0(__rdtsc()) {} ~SimCostScope() { sim_cost_add(slot, (double)(__rdtsc() - t0) * tsc_seconds); } };

// ---- GX FIFO sink ----
void gx_write(uint32_t value, int bytes);  // write-gather pipe data
void gx_frame_present(uint32_t xfb_addr);
void gx_stats(uint64_t* commands, uint64_t* draws, uint64_t* vertices, uint32_t* efb_copies);
extern uint64_t g_disc_reads, g_disc_bytes;
extern bool g_has_window;

// ---- MMIO (0xCC000000 range) ----
uint32_t mmio_read(uint32_t addr, int bytes);
void mmio_write(uint32_t addr, uint32_t value, int bytes);

// ---- input ----
struct PadState { uint16_t button; int8_t stick_x, stick_y, sub_x, sub_y; uint8_t trig_l, trig_r, analog_a, analog_b; int8_t err; };
void input_poll(PadState out[4]);
// The in-game menu: input_poll asks for it when any port's routed buttons come to hold all of `mask`
// (GameCube PAD bits; 0 turns it off). Taken once per press.
void input_set_menu_buttons(uint16_t mask);
bool input_take_menu_request();
// The menu asked for by the game itself (Options > Port Settings): taken like a press.
void input_request_menu();
// After the menu closes: the game sees no buttons until every controller has let go, so the A or
// Start that closed it is not pressed in the game too.
void input_hold_until_release();
// Something other than the controllers playing the game: called in the game's PADRead after the
// controllers (and Phillip's AI) are read, it may change what the game sees. The launcher over the
// running game gives it nothing; replay playback gives it the recorded inputs. Null: no change.
// Set and called on the simulation thread.
void set_game_pad_filter(std::function<void(PadState pads[4])> filter);
void apply_game_pad_filter(PadState pads[4]);
// The clip buttons (0 off): held together on any controller they mark a moment of the match being
// recorded. input_take_clip_events returns what happened since the last call: 1 pressed, 2 let go
// (the mark stands), 4 let go after the menu buttons were held too (no mark).
void input_set_clip_buttons(uint16_t mask);
uint32_t input_take_clip_events();
// The controllers as they are right now, routed to the game's ports exactly as input_poll routes
// them, with none of input_poll's side effects (no overlay snapshot, no settings chord, no script):
// for the early-input sampler, which reads between the game's polls on its own thread.
void input_read_devices(PadState out[4]);
// A menu takes typed text (told each frame): the keyboard is no controller meanwhile, nor after it until its keys are
// let go (typing_keys.h). input_typing_held: that still holds, as of the last read of the controllers.
void input_typing(bool on);
bool input_typing_held();
bool input_caps_lock();
// How many times the game has read its controllers (input_poll): input suggestions tell from it which
// frame a sampled read belongs to.
uint64_t input_game_polls();
// Seconds since a controller last changed (a button, a stick or trigger moved) in what input_poll read: the YouGame
// lobby's idle mark (lobby_service set_idle_clock).
double input_idle_seconds();
// Scripted runs (--script): true while a script is driving the pads, and the pads the script will
// deliver at retrace `retrace` (no state is changed by asking).
bool input_script_active();
void input_script_peek(uint32_t retrace, PadState out[4]);
// Online: the game frame whose pad was just sent, for scripts that count game frames
// (MELEE_TEST_SCRIPT_PAD_FRAMES).
void input_note_pad_frame(int32_t frame);
// The state the game read on the last PADRead, for the on-screen controller overlay.
void input_last_pads(PadState out[4]);
// GameCube controller adapter (WUP-028 over WinUSB): fills plugged ports, returns their mask.
// game_poll: this is the game's own read of its controllers (PADRead), which input suggestions count.
uint32_t gcadapter_poll(PadState out[4], bool game_poll = false);
// Input suggestions (Slippi Online): every report the adapter delivers, with the game's poll count of
// each adapter port at the moment it was stored, from the adapter read thread. Null to stop.
using GcAdapterReportFn = void (*)(const uint64_t poll_counts[4], const uint8_t report[37]);
void gcadapter_set_report_callback(GcAdapterReportFn fn);
// Waits until the adapter has delivered a report since `*seen` (a count this keeps), at most `timeout_us`. True when
// one came. For a thread that watches the controller between the game's reads (early inputs): it wakes with each
// reading, not on a timer. With no adapter it is a plain wait.
bool gcadapter_wait_report(uint64_t* seen, int timeout_us);
uint64_t gcadapter_game_polls(int port);
// One adapter port of a report as gcadapter_poll would give it (the stored origin subtracted). False
// while no controller is there or its origin is not known yet.
bool gcadapter_convert(int port, const uint8_t report[37], PadState& out);
// A port's sticks and triggers as its controller sends them in the newest report, nothing taken off (stick x, y, C-stick x, y,
// L, R). False: nothing is plugged in there. A PhobGCC shows its settings in these (app/controllers_menu.cpp).
bool gcadapter_sent(int port, uint8_t out[6]);
// Input suggestions: the 8 pad bytes the game would send online for this adapter port's report:
// gcadapter_convert, the port's bindings and controller options, then the game's rest clamp. False
// when the game would not see it as is (window in the background, the launcher has the controls).
bool input_suggestion_pad(int adapter_port, const uint8_t report[37], uint8_t out[8]);
// The adapter port that feeds a game port, -1 when it is fed by something else.
int input_port_adapter(int game_port);
// Measured incoming USB reports per second, shared by the four adapter sockets; zero if stale.
double gcadapter_poll_rate_hz();
// Why a plugged-in adapter cannot be read (another program has it, no driver), in words for the
// Controls tab; empty when there is nothing to say.
std::string gcadapter_problem();
// The same for a Switch Online GameCube controller on USB that cannot be started (Steam holds it,
// no driver on its command interface); empty once it streams.
std::string switch_pad_problem();
bool steam_running();   // steam.exe is running (it takes adapters and Switch controllers)
// Reconnect and recalibrate the adapter on its worker, without blocking game/render threads.
bool gcadapter_request_reset();
bool gcadapter_reset_pending();
void gcadapter_rumble(int port, bool on);
// Rumble for an IN-GAME port, delivered to whichever adapter socket the port assignment routes to
// that port (or nowhere, for a device without a motor). The game names ports, not sockets: a
// player plugged into socket 2 and playing as port 1 online used to feel the OPPONENT's rumble,
// because port 2's motor command went straight to socket 2.
// The player's own switch for controller rumble (Controls tab), on by default. The game's rumble
// option is not reachable in Slippi's online menus, so this is the only way to turn it off there.
extern std::atomic<bool> g_rumble_enabled;
// Background input (Game tab), on by default. On: controllers keep playing while another window has
// focus, as they always have, and the keyboard is read then too. Off: every port reads neutral
// until the game window has focus again, as in Dolphin with Background Input unticked.
extern bool g_background_input;
void input_rumble(int game_port, bool on);
// Immediately clear any motors that were active when the Controls switch is turned off.
void input_stop_all_rumble();
// Rumble for the local netplay player through the first assigned rumble-capable input source.
void input_rumble_local(bool on);
// Forget a port's stored neutral so the next report re-establishes it (-1 for every port). The game
// asks for this through PADRecalibrate.
void gcadapter_recalibrate(int port);
void gcadapter_shutdown();
// EXPERIMENTAL, untested against hardware. Nintendo Switch Pro Controller (also the Joy-Cons and
// the SNES Online pad) over USB or Bluetooth HID. Fills the slots that are sending input and returns
// their mask, plus the raw SWPRO_* button bits for the remappable binding table. See switch_pro.cpp
// for why this needs more than Raw Input.
uint32_t switchpro_poll(PadState out[4], uint16_t buttons[4]);
void switchpro_recalibrate(int slot);
void switchpro_shutdown();

// Guest call helpers for HLE code.
void call_guest(uint32_t addr, uint32_t r3 = 0, uint32_t r4 = 0, uint32_t r5 = 0, uint32_t r6 = 0);

}  // namespace host

// Thrown by hle::OSLoadContext to unwind a guest interrupt/exception handler.
struct LoadContextUnwind { uint32_t context; };

// Unwind a normal game stop so renderer threads can drain and join.
struct ExitRequested { int code; };
