// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#include <windows.h>

#include "crt_mode.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "beam_shader.h"
#include "gx_core.h"
#include "host.h"
#include "window.h"
#include "slippi_online.h"

#ifdef MELEE_HAS_CRT
#include "crt/crt_display.h"
#include "crt/groovy_mister.h"
#include "crt/vrr_pacer.h"
#endif

namespace app {

#ifdef MELEE_HAS_CRT
namespace {

// The game's frames follow the beam: the host waits in begin_frame, the renderer in frame_ready.
class Session final : public host::FramePacer, public gx::PresentPacer {
public:
  // One of the two outputs: a CRT on this PC's CRT Emudriver card, or a Groovy MiSTer on the network.
  // Frame delay is the same for both; only where the beam comes from and what a flip is differ.
  crt::CrtDisplay display;
  crt::win32::Win32Clock mister_clock;
  std::unique_ptr<crt::mister::Output> mister;
  double period = 1.0 / 59.94;

  bool active() const { return mister ? mister->active() : display.active(); }
  crt::FrameDelay& delay() { return mister ? mister->frame_delay() : display.frame_delay(); }
  crt::Clock& clock() { return mister ? static_cast<crt::Clock&>(mister_clock) : display.clock(); }
  int online_reserve = 8;   // CrtSettings::online_reserve
  // A flat panel faster than 60 Hz (flat_pacing_start): the game keeps the host's own 60 Hz clock
  // (Slippi Online's speed nudges included) and each frame, once its tick has come, starts as late
  // as its work allows before the next refresh it can reach, flipping in that refresh's blank.
  bool own_clock = false;
  double next_tick = 0;
  // VRR + Frame delay with the beam simulator: 59.94 Hz offline too, as without the beam (VrrSession).
  // Online Slippi's own speed (16667/16683) makes it 59.94 already.
  bool console_rate = false;
  double game_period() const {
    return (console_rate && !slippi::online::is_online_match() ? 0.016683 : 0.016667) / host::emulation_speed();
  }
  void wait_for_tick() {
    crt::Clock& c = clock();
    double now = c.now();
    next_tick = next_tick > 0 ? next_tick + game_period() : now;
    if (now - next_tick > 0.034) next_tick = now;   // after a stall, go on at 60 Hz instead of racing to catch up
    while (next_tick - now > 0.002) { Sleep(1); now = c.now(); }
    while (c.now() < next_tick) YieldProcessor();
  }

  void begin_frame() override {
    // Beam timing > Lock: online too, as CRT mode (the opponent's Slippi time sync meets our fixed
    // speed, and holds or catch-up frames cover what is left); not while the game is sped up or slowed
    // for something else (watching a live game at 2x).
    if (beam_lock_ok) set_locked(slippi::online::is_online_match() || host::emulation_speed() == 1.0);
    if (own_clock) wait_for_tick();
    slot_tick_ = next_tick;
    crt::FrameDelay& d = delay();
    // Online, one tick may have to simulate a full Slippi rollback (7 frames) besides its own.
    d.budget().set_reserve_sim_frames(slippi::online::is_online_match() ? online_reserve : 1);
    slot_ = d.begin_frame();
    have_slot_ = true;
    submitted_ = gpu_submitted_ = ready_ = waited_ = 0.0;
  }
  double period_s() const override { return own_clock ? game_period() : period; }

  // The CRT beam simulator under flat-panel frame delay: N refreshes per game frame (0: not running).
  int beam_n = 0;
  int beam_refreshes() const override { return beam_n > 1 ? beam_n : 0; }
  // Every refresh is V-Synced: the display flips it at its own blank (FrameDelayConfig::latched), and we
  // only time when it is handed over. Flipping at once, timed into the blank, was tried first: a 1440p
  // 300 Hz panel's blank is 0.1 ms, less than the present call's own jitter, so a third of the frames tore
  // at the top, dark under the beam (docs/beam-simulator.md, "Latched flips").
  bool beam_refreshes_latched() const override { return true; }
  // Refresh 0 is timed by the frame's own slot; the later ones by the last finished frame's.
  const crt::Slot* beam_slot(int k) const { return k == 0 ? (have_slot_ ? &slot_ : nullptr) : (have_last_ ? &last_slot_ : nullptr); }
  bool beam_refresh_due(int k, double cost_s) override {
    const crt::Slot* s = beam_slot(k);
    if (!s || k == 0) return true;   // the frame's first refresh is always shown
    // A refresh that would miss its blank would wait in line and push every later one back: left out,
    // as is the one after a present that came too late (it is in line already).
    const bool late = behind_ || clock().now() + cost_s > delay().latch_by(*s, k);
    behind_ = false;
    if (late) ++beam_skipped_;
    return !late;
  }
  // The game keeps its own clock under the beam too (it never runs at refresh / N), so a cycle is now and
  // then a refresh short or long; the renderer stretches the scan over it (FrameDelay::plan_cycle).
  int beam_cycle_refreshes(int n, bool swap) override {
    if (!have_slot_) return n;
    // LCD protection: the game's clock and the picture move by one refresh together, later and earlier in turn,
    // so no frame waits longer for its flip and the game's average speed stays. Paced by the display (Lock),
    // always later: there is no clock to move.
    int shift = 0;
    if (swap) {
      shift = own_clock && swap_earlier_ ? -1 : 1;
      swap_earlier_ = !swap_earlier_;
      if (own_clock) { next_tick += shift * refresh_period; slot_tick_ += shift * refresh_period; }
    }
    const int count = delay().plan_cycle(slot_, n, own_clock ? slot_tick_ + game_period() : -1.0, beam_cost_, shift, held_to_);
    held_to_ = 0;
    cycle_count_ = count;
    planned_at_ = clock().now();
    if (slot_.pushed) ++beam_late_;
    else if (count < n) ++beam_short_;
    else if (count > n) ++beam_long_;
    return count;
  }
  // Beam timing > Lock to display: every game frame exactly N refreshes, the game paced by the display
  // (as CRT mode at 59.94 Hz). Allowed only for a display within 0.05% of N x 59.94 Hz, the console's
  // and Slippi Dolphin's speed (a custom resolution made for it).
  bool beam_lock_ok = false;
  bool locked = false;
  double refresh_period = 0;
  void set_locked(bool on) {
    if (on == locked) return;
    locked = on;
    crt::FrameDelay& d = delay();
    crt::FrameDelayConfig c = d.config();
    c.every_refresh = on;
    c.refreshes_per_frame = on ? beam_n : 1;
    d.set_config(c);
    own_clock = !on;
    period = on ? refresh_period * beam_n : refresh_period;
    next_tick = 0;
    host::log("display: beam timing %s", on ? "locked to the display: every frame exactly the same refreshes"
                                            : "on the game's own clock, the scan stretched to fit (the game's speed was changed)");
  }
  // The game is late: beam_keeper.h shows the last picture evenly lit from the refresh the next frame was to
  // have. It steps in where plan_cycle would give that refresh up, so a frame that can still make it does.
  bool beam_hold_from(double* in_s, double* period_s) override {
    if (!have_last_ || beam_n < 2) return false;
    *in_s = delay().latch_by(last_slot_, cycle_count_) - std::max(beam_cost_, 0.0003) - clock().now();
    *period_s = delay().timing().period_s;
    return true;
  }
  void beam_held(int k) override {
    held_to_ = delay().refresh_deadline(last_slot_, cycle_count_ + k);
    if (clock().now() > delay().refresh_window_start(last_slot_, cycle_count_ + k)) behind_ = true;
    ++beam_held_;
  }
  void beam_refresh_ready(int k) override {
    if (const crt::Slot* s = beam_slot(k)) delay().wait_for_latch(*s, k);
  }
  void beam_refresh_presented(int k) override {
    const crt::Slot* s = beam_slot(k);
    if (s && clock().now() > delay().refresh_window_start(*s, k)) behind_ = true;
  }

  void frame_submitted() override {
    if (have_slot_ && !submitted_) submitted_ = clock().now();
  }
  void gpu_submitted() override {
    if (have_slot_ && submitted_ && !gpu_submitted_) gpu_submitted_ = clock().now();
  }
  // The MiSTer: the picture is packed (and compressed) here, as part of the frame's work.
  bool wants_pixels() const override { return mister != nullptr; }
  void frame_pixels(const uint8_t* rgba, int width, int height, size_t pitch) override {
    if (mister) mister->set_picture_rgba(rgba, width, height, pitch);
  }
  void frame_ready() override {
    if (!have_slot_) {
      if (mister) mister->send_picture();   // a second picture in one tick: it just goes
      return;
    }
    ready_ = clock().now();
    if (beam_n > 1) {
      // What refresh 0 still needs when its cycle is planned: the slowest lately, an odd stall aside.
      beam_cost_ = std::min(0.001, std::max(ready_ - planned_at_, beam_cost_ * 0.98));
      delay().wait_for_latch(slot_, 0);
    } else {
      delay().wait_for_flip_window(slot_);
    }
    waited_ = clock().now();
    // The MiSTer's flip is the send: its header reaches the FPGA when frame delay planned, and the
    // picture streams in behind it, ahead of the beam.
    if (mister) mister->send_picture();
  }
  void presented() override {
    if (!have_slot_ || !ready_) { have_slot_ = false; return; }   // a second picture in one tick: it just flips
    // The MiSTer's flip was the start of the send (the window's own present does not count).
    const double now = mister ? waited_ : clock().now();
    const double submitted = submitted_ ? submitted_ : ready_;
    crt::WorkSample sample;
    // The game's work up to its picture, then the renderer's up to the finished frame. Neither the
    // wait for the hidden window nor the present call itself (no earlier start helps those).
    sample.sim_s = std::max(0.0, submitted - slot_.start_time);
    sample.frames_simulated = std::max(1, slippi::online::take_frames_simulated());
    sample.other_s = std::max(0.0, ready_ - submitted);
    delay().end_frame(slot_, sample, now);
    if (!mister) delay().note_present(now - waited_);   // the flip lead (flat panels; off on a CRT)
    // Where each frame's time went, every frame (the budget leaves out stalls longer than any plan,
    // which is exactly what a too-slow PC has every frame).
    const double gpu_in = gpu_submitted_ ? gpu_submitted_ : submitted;
    times_[0].push_back(sample.sim_s);
    times_[1].push_back(std::max(0.0, gpu_in - submitted));
    times_[2].push_back(std::max(0.0, ready_ - gpu_in));
    times_[3].push_back(std::max(0.0, waited_ - ready_));
    times_[4].push_back(mister ? mister->last_send_s() : std::max(0.0, now - waited_));
    times_[5].push_back(std::max(0.0, ready_ - slot_.start_time));
    times_[6].push_back(slot_.flip_deadline - slot_.start_time);
    if (beam_n > 1 && now > slot_.window_start) behind_ = true;   // in line behind its own refresh
    last_slot_ = slot_;
    have_last_ = true;
    have_slot_ = false;
    if (++frames_ % 600 == 0) {
      log_stats("crt"); log_times(); log_mister();
      if (beam_n > 1) {
        host::log("crt: beam simulator, %d refreshes a frame, V-Synced: %ld frames a refresh late, %ld refreshes left out; "
                  "%ld cycles a refresh shorter, %ld longer (the game's clock against the display's); %ld refreshes held evenly lit while the game was late; beam pass %.2f ms",
                  beam_n, beam_late_, beam_skipped_, beam_short_, beam_long_, beam_held_, beam_cost_ * 1000.0);
        beam_held_ = beam_late_ = beam_skipped_ = beam_short_ = beam_long_ = 0;
      }
    }
  }

  void log_mister() {
    if (!mister) return;
    crt::mister::Beam& b = mister->beam();
    const crt::mister::Status& st = b.last();
    host::log("mister: %ld pictures sent (%ld failed), last send %.2f ms | headers landed %+.2f lines from plan on average "
              "(worst %+.2f, %ld echoes), one way %.3f ms | FPGA frame %u line %u%s%s",
              mister->sent(), mister->send_errors(), mister->last_send_s() * 1000.0, b.mean_echo_error_lines(),
              b.worst_echo_error_lines(), b.echoes(), b.one_way_s() * 1000.0, st.frame, st.vcount,
              st.vram_synced ? "" : ", not synced (red screen)", st.frameskip ? ", it skipped a field" : "");
    b.reset_echo_stats();
  }

  // "game" is the simulation and the GX decode up to the picture; "render" the renderer's own CPU
  // work until the GPU has it all; "gpu" what is left for the GPU after that; "wait" the hold for the
  // hidden window; "present" the present call; "work" start to finished frame, against "plan", the
  // time frame delay gave it.
  void log_times() {
    static const char* names[7] = {"game", "render", "gpu", "wait", "present", "work", "plan"};
    std::string line = "crt: per frame (mean / 95% / worst ms):";
    for (int i = 0; i < 7; ++i) {
      std::vector<double>& v = times_[i];
      if (v.empty()) continue;
      double sum = 0; for (double x : v) sum += x;
      std::vector<double> s = v; std::sort(s.begin(), s.end());
      const double p95 = s[std::min(s.size() - 1, (size_t)(s.size() * 0.95))];
      char part[80];
      std::snprintf(part, sizeof part, " %s %.2f / %.2f / %.2f%s", names[i], 1000.0 * sum / v.size(), 1000.0 * p95, 1000.0 * s.back(), i < 6 ? "," : "");
      line += part;
      v.clear();
    }
    host::log("%s", line.c_str());
  }

  void log_stats(const char* what) {
    crt::FrameDelay& d = delay();
    const crt::FrameDelayStats& s = d.stats();
    crt::FrameBudget& b = d.budget();
    host::log("%s: %ld frames, %ld late flips (%ld work, %ld present call), %ld torn where seen (last at line %d), "
              "%ld late starts, %ld resyncs, %ld beam errors | budget %.2f ms (sim %.2f ms per frame, other %.2f ms), "
              "start line %d, mean wait for the window %.2f ms",
              what, s.frames, s.misses, s.work_late, s.present_late, s.visible_tears, s.last_tear_line, s.late_starts, s.resyncs,
              s.beam_errors, b.budget_s() * 1000.0, b.sim_per_frame_q() * 1000.0, b.other_q() * 1000.0, d.start_line(),
              s.mean_window_wait_s() * 1000.0);
  }

private:
  std::vector<double> times_[7];
  double gpu_submitted_ = 0.0, waited_ = 0.0;
  crt::Slot slot_, last_slot_;
  bool have_slot_ = false, have_last_ = false;
  bool swap_earlier_ = false;   // LCD protection: the next shift is a refresh earlier
  double slot_tick_ = 0;   // own_clock: the game tick the slot started from
  long beam_late_ = 0, beam_skipped_ = 0, beam_short_ = 0, beam_long_ = 0, beam_held_ = 0;
  int cycle_count_ = 0;      // the last cycle's refreshes, and the deadline of the last one held after it (0: none)
  double held_to_ = 0;
  bool behind_ = false;      // a present came after its blank began: it waits in line, so the next one is left out
  double planned_at_ = 0, beam_cost_ = 0.0005;
  double submitted_ = 0.0, ready_ = 0.0;
  long frames_ = 0;
};

Session* g_session = nullptr;   // lives for the program; the exit hook may run at any point

// VRR with frame delay's timing (Video > Sync > VRR, VRR + Frame delay On; docs/vrr-frame-delay-plan-2026-12-21.md).
// A G-Sync or FreeSync screen waits for us and a flip starts its scan, so there is no beam to read: the
// game keeps its own clock at 59.94 Hz (the console's, as CRT mode; online Slippi's speed and nudges), each
// frame starts on its tick and is flipped one work budget later (crt::VrrPacer). With the CRT beam
// simulator a frame is N refreshes, one every game period / N, so the screen runs at exactly N x the
// game's rate: every frame N refreshes, Slippi's nudges followed.
class VrrSession final : public host::FramePacer, public gx::PresentPacer {
public:
  crt::win32::Win32Clock clock;
  std::unique_ptr<crt::VrrPacer> pacer;
  int beam_n = 0;
  bool running = false;
  double top_period = 1.0 / 60.0;   // one refresh at the top of the screen's range

  // Whether VRR is really on (Direct3D: dxgi_flip_stats.h). With it a flip starts the scan, so the time
  // from the present to the refresh it shows at is short and steady; without it the flip waits for the
  // next fixed refresh, so that time spreads over a whole refresh. Logged with the stats.
  bool wants_flip_times() const override { return true; }
  void flip_landed(double s) override {
    if (s > -0.001 && s < 0.1) landed_.push_back(s);
  }
  void log_landed(const char* what) {
    if (landed_.size() < 30) {
      host::log("%s: no flip times from the screen (Vulkan has none on Windows: check by eye, with the launcher's tear test)", what);
      landed_.clear();
      return;
    }
    std::vector<double> v = landed_;
    std::sort(v.begin(), v.end());
    const double lo = v[v.size() / 10], mid = v[v.size() / 2], hi = v[v.size() * 9 / 10];
    const bool steady = hi - lo < 0.4 * top_period;
    host::log("%s: flips reached the screen %.2f ms after the present (10%%-90%% %.2f to %.2f ms, over %zu flips): %s", what,
              mid * 1000.0, lo * 1000.0, hi * 1000.0, v.size(),
              steady ? "steady, as with VRR on"
                     : "spread over a refresh: VRR looks off for this window (turn on G-Sync or FreeSync for it, and play "
                       "fullscreen), or Sync > Frame delay suits this screen better");
    landed_.clear();
  }

  // 59.94 Hz offline too (the user's choice, 2026-12-21); online Slippi sets the speed (16667/16683 and
  // its nudges); another speed (watching a live game at 2x) divides it.
  static double game_period() {
    return (slippi::online::is_online_match() ? 0.016667 : 0.016683) / host::emulation_speed();
  }
  double step() const { return beam_n > 1 ? game_period() / beam_n : game_period(); }

  void begin_frame() override {
    double now = clock.now();
    next_tick_ = next_tick_ > 0 ? next_tick_ + game_period() : now;
    if (now - next_tick_ > 0.034) next_tick_ = now;   // after a stall, go on rather than race to catch up
    while (next_tick_ - now > 0.002) { Sleep(1); now = clock.now(); }
    while (clock.now() < next_tick_) YieldProcessor();
    pacer->budget().set_reserve_sim_frames(slippi::online::is_online_match() ? 8 : 1);
    slot_ = pacer->begin_frame();
    have_slot_ = true;
    submitted_ = ready_ = waited_ = 0.0;
  }
  double period_s() const override { return game_period(); }

  void frame_submitted() override { if (have_slot_ && !submitted_) submitted_ = clock.now(); }
  void frame_ready() override {
    if (!have_slot_) return;   // a second picture in one tick: it just flips
    ready_ = clock.now();
    pacer->wait_for_flip(slot_);
    waited_ = clock.now();
  }
  void presented() override {
    if (!have_slot_ || !ready_) { have_slot_ = false; return; }
    const double now = clock.now();
    const double submitted = submitted_ ? submitted_ : ready_;
    crt::WorkSample s;
    s.sim_s = std::max(0.0, submitted - slot_.start_time);
    s.frames_simulated = std::max(1, slippi::online::take_frames_simulated());
    s.other_s = std::max(0.0, ready_ - submitted);
    pacer->end_frame(slot_, s, now);
    pacer->note_present(now - waited_);
    last_slot_ = slot_;
    have_last_ = true;
    have_slot_ = false;
    if (++frames_ % 600 == 0) { log_stats("vrr"); log_landed("vrr"); }
  }

  int beam_refreshes() const override { return beam_n > 1 ? beam_n : 0; }
  int beam_cycle_refreshes(int n, bool) override { return n; }   // always N: the screen follows our steps
  // A guard: a refresh that would come within half a step of the next frame's flip is left out.
  bool beam_cycle_over(int k) override {
    if (!have_last_ || k <= 0) return false;
    const double next_flip = last_slot_.start_time + game_period() + pacer->budget().budget_s();
    return crt::VrrPacer::refresh_time(last_slot_, k, step()) > next_flip - 0.5 * step();
  }
  // Refresh 0 is the frame's own flip (never skipped). A later one that can no longer land on its time
  // (after a late frame) is skipped, so the steps behind it stay on time.
  bool beam_refresh_due(int k, double cost_s) override {
    (void)cost_s;
    if (k == 0 || !have_last_) return true;
    if (pacer->refresh_on_time(last_slot_, k, step())) return true;
    pacer->note_skipped_refresh();
    return false;
  }
  void beam_refresh_ready(int k) override {
    if (have_last_) pacer->wait_for_refresh(last_slot_, k, step());
    refresh_waited_ = clock.now();
  }
  void beam_refresh_presented(int k) override {
    const double now = clock.now();
    if (have_last_) pacer->note_refresh(last_slot_, k, step(), now);
    if (refresh_waited_ > 0) pacer->note_present(now - refresh_waited_);
    refresh_waited_ = 0;
  }

  void log_stats(const char* what) {
    const crt::VrrStats& st = pacer->stats();
    crt::FrameBudget& b = pacer->budget();
    host::log("%s: %ld frames at %.3f Hz, %ld flipped late (worst %.2f ms; the screen waited) | budget %.2f ms (sim %.2f ms "
              "per frame, other %.2f ms), presents start %.3f ms early (%.3f learned)%s",
              what, st.frames, 1.0 / game_period(), st.late, st.worst_late_s * 1000.0, b.budget_s() * 1000.0,
              b.sim_per_frame_q() * 1000.0, b.other_q() * 1000.0, pacer->flip_lead_s() * 1000.0,
              pacer->learned_flip_lead_s() * 1000.0, beam_n > 1 ? "" : "");
    if (beam_n > 1)
      host::log("%s: beam simulator, %d refreshes a frame every %.3f ms: %ld refreshes late, %ld skipped after a late frame",
                what, beam_n, step() * 1000.0, st.late_refreshes, st.skipped_refreshes);
  }

private:
  std::vector<double> landed_;
  crt::VrrSlot slot_, last_slot_;
  bool have_slot_ = false, have_last_ = false;
  double next_tick_ = 0, submitted_ = 0, ready_ = 0, waited_ = 0, refresh_waited_ = 0;
  long frames_ = 0;
};

VrrSession* g_vrr = nullptr;
void* g_priority = nullptr;

void restore_on_exit() { crt::emergency_restore_display(); }

}  // namespace
#endif

void crt_emergency_restore() {
#ifdef MELEE_HAS_CRT
  crt::emergency_restore_display();
#endif
}

bool crt_available() {
#ifdef MELEE_HAS_CRT
  return true;
#else
  return false;
#endif
}

#ifdef MELEE_HAS_CRT
// Groovy MiSTer output: the CRT hangs off a MiSTer on the network. The modeline comes from Switchres'
// generator for the same monitor preset and geometry; the picture is the game's own 640 wide (the
// MiSTer's clock is fine enough without super resolution). The renderer stays on this PC's own GPU.
static CrtStart mister_start(const CrtSettings& s, const std::string& log_dir) {
  (void)log_dir;
  CrtStart out;
  std::string host_name = s.mister_host;
  if (host_name.empty()) {
    host::log("crt: no MiSTer address set; looking for one on the network");
    const std::vector<std::string> found = crt::mister::find(0.6);
    if (found.empty()) {
      out.status = "Off this session: no Groovy MiSTer answered on the network. Load the Groovy core, or set its address.";
      host::log("crt: %s", out.status.c_str());
      return out;
    }
    host_name = found.front();
    host::log("crt: found a Groovy MiSTer at %s%s", host_name.c_str(), found.size() > 1 ? " (and others; the first is used)" : "");
  }
  crt::ModeRequest req;
  req.width = 640;
  req.height = s.interlaced ? 480 : 240;
  req.interlaced = s.interlaced;
  req.refresh_hz = 59.94;
  req.monitor = s.monitor;
  req.h_size = s.h_size;
  req.h_shift = s.h_shift;
  req.v_shift = s.v_shift;
  crt::mister::Modeline line;
  std::string error;
  if (!crt::mister::switchres_modeline(req, &line, &error)) {
    out.status = "Off this session: " + error;
    host::log("crt: %s", error.c_str());
    return out;
  }
  if (!error.empty()) host::log("crt: %s", error.c_str());
  crt::mister::OutputConfig cfg;
  cfg.host = host_name;
  cfg.lz4 = s.mister_lz4;
  cfg.delay.top_overscan_lines = s.top_overscan;
  cfg.delay.bottom_overscan_lines = s.bottom_overscan;
  cfg.delay.flip_window_delay_lines = s.flip_delay;
  cfg.budget.quantile = s.quantile;
  cfg.budget.max_s = 0.015;
  host::log("crt: Groovy MiSTer at %s, %s, monitor %s: %s", host_name.c_str(), s.interlaced ? "480i" : "240p", s.monitor.c_str(),
            line.describe().c_str());
  host::log_flush();
  auto output = std::make_unique<crt::mister::Output>(g_session->mister_clock);
  if (!output->open(cfg, line, &error)) {
    out.status = "Off this session: " + error;
    host::log("crt: %s; MiSTer output is off for this session", error.c_str());
    return out;
  }
  g_session->mister = std::move(output);
  crt::FrameDelay& d = g_session->delay();
  g_session->period = d.timing().period_s;
  out.active = true;
  out.mister = true;
  out.width = line.h_active;
  out.height = line.v_active;
  char status[256];
  std::snprintf(status, sizeof status, "On: %dx%d%s at %.3f Hz on the MiSTer at %s.", line.h_active, line.v_active,
                line.interlaced() ? "i" : "p", 1.0 / g_session->period, host_name.c_str());
  out.status = status;
  out.device_name = host_name;
  host::log("crt: %s", g_session->mister->describe().c_str());
  host::log("crt: frame delay from line %d; sends wait for line %d and may land until line %d of the next field",
            d.start_line(), d.window_start_line(), d.deadline_line());
  return out;
}
#endif

std::vector<std::string> crt_find_misters() {
#ifdef MELEE_HAS_CRT
  return crt::mister::find(0.5);
#else
  return {};
#endif
}

void flat_pacing_tune(int flip_us) {
#ifdef MELEE_HAS_CRT
  if (g_vrr && g_vrr->running) {
    crt::VrrConfig c = g_vrr->pacer->config();
    c.flip_lead_offset_s = -flip_us * 1e-6;
    g_vrr->pacer->set_config(c);
    host::log("display: VRR + frame delay flip timing %+.2f ms", flip_us / 1000.0);
    return;
  }
  if (!g_session || !g_session->active() || g_session->mister) return;
  crt::FrameDelay& d = g_session->delay();
  crt::FrameDelayConfig c = d.config();
  if (!c.learn_flip_lead) return;   // CRT mode: its own tuning (crt_tune)
  c.flip_lead_offset_s = -flip_us * 1e-6;
  d.set_config(c);
  host::log("display: frame delay flip timing %+.2f ms (presents start %.3f ms early, %.3f learned)", flip_us / 1000.0,
            d.flip_lead_s() * 1000.0, d.learned_flip_lead_s() * 1000.0);
#else
  (void)flip_us;
#endif
}

CrtStart vrr_pacing_start(void* hwnd, bool beam, int flip_us) {
  CrtStart out;
#ifndef MELEE_HAS_CRT
  (void)hwnd; (void)beam; (void)flip_us;
  out.status = "This build has no CRT support (the frame delay code is part of it).";
  return out;
#else
  (void)hwnd;
  const double hz = host::window_refresh_rate();   // the top of the screen's range, as Windows reports it
  if (hz < 59.0) {
    out.status = "Off: the screen reports less than 60 Hz.";
    host::log("display: VRR + frame delay %s", out.status.c_str());
    return out;
  }
  // The beam simulator wants N refreshes a frame with N x 60 Hz at the very top of the screen's range (N is
  // worked out from that top): 299.70 Hz on a 300 Hz screen leaves 3 us a refresh, so any flip a hair early
  // or late changes how long a band stays lit, which shows as flicker. Frame delay's V-Synced refreshes keep
  // the screen at its top rate, where VRR is a fixed refresh, and time the frames the same way.
  if (beam && gx::beam_frames_per_hz(hz) > 1 && gx::beam_frames_per_hz(hz) * 59.94 > 0.97 * hz) {
    host::log("display: VRR + frame delay: with the CRT beam simulator the screen runs at its top rate (%.2f Hz), where VRR has "
              "no room to follow: frame delay's V-Synced refreshes instead", hz);
    CrtStart fixed = flat_pacing_start(hwnd, true, flip_us, false);
    if (fixed.active) {
      g_session->console_rate = true;
      const double extra = g_session->refresh_period > 0 ? 0.016683 / g_session->refresh_period - g_session->beam_n : 0.0;
      if (std::fabs(extra) > 1e-5)
        host::log("display: VRR + frame delay: the game at 59.94 Hz: one frame in %.0f is a refresh %s, its scan stretched over it "
                  "(never, with the screen at %.2f Hz)", 1.0 / std::fabs(extra), extra > 0 ? "longer" : "shorter",
                  g_session->beam_n * 59.94);
    }
    return fixed;
  }
  if (!g_vrr) g_vrr = new VrrSession();
  crt::BudgetConfig budget;
  budget.max_s = 0.015;
  crt::VrrConfig cfg;
  cfg.flip_lead_offset_s = -flip_us * 1e-6;
  cfg.min_step_s = 1.0 / (hz * 0.9998);   // never faster than the screen's top rate (a hair of room)
  g_vrr->top_period = 1.0 / hz;
  g_vrr->pacer = std::make_unique<crt::VrrPacer>(g_vrr->clock, budget, cfg);
  // N as the renderer works it out (beam_frames_per_hz on the same reported rate), so both agree.
  g_vrr->beam_n = beam ? gx::beam_frames_per_hz(hz) : 0;
  g_vrr->running = true;
  if (beam && g_vrr->beam_n > 1) {
    const double want = g_vrr->beam_n * 59.94;
    host::log("display: VRR + frame delay with the CRT beam simulator: %d refreshes a frame, %.2f Hz on a screen whose top is "
              "%.2f Hz%s", g_vrr->beam_n, want, hz, want > hz * 0.9998 ? " (above it: refreshes that cannot keep up are skipped)" : "");
  } else if (beam) {
    host::log("display: VRR + frame delay: the CRT beam simulator cannot run at %.2f Hz (not a whole 2 to 16 times 60 Hz)", hz);
  }
  host::log("display: VRR + frame delay: the game at 59.94 Hz on its own clock, each frame flipped its work budget after its "
            "tick. Needs G-Sync or FreeSync on for this screen (and fullscreen); without it frames may tear");
  out.active = true;
  out.status = "On: VRR with frame delay's timing.";
  return out;
#endif
}

CrtStart flat_pacing_start(void* hwnd, bool beam, int flip_us, bool beam_lock) {
  CrtStart out;
#ifndef MELEE_HAS_CRT
  (void)hwnd; (void)beam; (void)flip_us; (void)beam_lock;
  out.status = "Frame delay needs the CRT module, which this build was made without.";
  host::log("display: %s", out.status.c_str());
  return out;
#else
  MONITORINFOEXW monitor{};
  monitor.cbSize = sizeof monitor;
  if (!hwnd || !GetMonitorInfoW(MonitorFromWindow((HWND)hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
    out.status = "Off: the window's display was not found.";
    host::log("display: frame delay %s", out.status.c_str());
    return out;
  }
  std::string device;
  for (const wchar_t* c = monitor.szDevice; *c; ++c) device += (char)*c;
  const double hz = host::window_refresh_rate();
  // About 60 Hz: one flip per game frame, the game at the display's measured rate (as on a CRT).
  // Faster (fixed refresh, no VRR): the game keeps its own 60 Hz clock and each frame flips in the
  // blank of the first refresh it can reach (Session::own_clock). Below 59 Hz a 60 Hz game cannot keep up.
  if (hz < 59.0) {
    char status[200];
    std::snprintf(status, sizeof status, "Off: %s runs at %.2f Hz; frame delay needs a display of 60 Hz or more.",
                  device.c_str(), hz);
    out.status = status;
    host::log("display: frame delay %s", out.status.c_str());
    return out;
  }
  if (!g_session) g_session = new Session();
  crt::CrtDisplayConfig cfg;
  cfg.delay.top_overscan_lines = 0;       // a panel shows every line: flips only in vertical blanking
  cfg.delay.bottom_overscan_lines = 0;
  cfg.delay.flip_window_delay_lines = 1;
  cfg.budget.max_s = 0.015;
  cfg.settle_s = 0.2;                     // no mode switch to settle from
  host::log("display: frame delay on %s, calibrating its beam", device.c_str());
  host::log_flush();
  std::string error;
  if (!g_session->display.open_desktop(device, cfg, &error)) {
    out.status = "Off: " + error;
    host::log("display: frame delay %s", out.status.c_str());
    return out;
  }
  crt::FrameDelay& d = g_session->display.frame_delay();
  g_session->period = d.timing().period_s;
  const double refresh_hz = 1.0 / g_session->period;
  // The CRT beam simulator: about N refreshes per game frame (the measured rate, as the renderer's
  // beam_frames_per_hz on the reported one), each refresh V-Synced, handed over in time for its blank. The game keeps its
  // own clock (never refresh / N: that would run it fast or slow, and ignore Slippi's speed nudges);
  // a cycle ends where the next frame's first refresh begins (Session::beam_cycle_refreshes).
  const int beam_n = beam ? gx::beam_frames_per_hz(refresh_hz) : 0;
  g_session->beam_n = beam_n;
  g_session->own_clock = refresh_hz > 61.0;
  g_session->refresh_period = g_session->period;
  g_session->locked = false;
  g_session->console_rate = false;   // vrr_pacing_start sets it
  g_session->beam_lock_ok = false;
  if (beam_n > 1 && beam_lock) {
    const double game_hz = 59.94;   // the console's speed: Slippi Dolphin's, and CRT mode's (crt_start)
    const double off = refresh_hz / beam_n / game_hz - 1.0;
    g_session->beam_lock_ok = std::fabs(off) <= 0.0005;
    host::log("display: beam timing > Lock: %.3f Hz / %d is %+.3f%% from %.2f Hz: %s", refresh_hz, beam_n,
              off * 100.0, game_hz, g_session->beam_lock_ok ? "locked, offline and online, as CRT mode"
              : "more than 0.05%, so the game keeps its own clock and the scan stretches (set the display to "
                "a custom refresh rate of N x 59.94 Hz)");
  }
  crt::FrameDelayConfig own = d.config();
  own.every_refresh = !g_session->own_clock;
  own.learn_flip_lead = true;   // a panel's blank is short: start each present early by what it takes to land
  own.flip_lead_offset_s = -flip_us * 1e-6;
  own.refreshes_per_frame = 1;   // frames on the game's clock: no lock to a whole number of refreshes
  own.latched = beam_n > 1;
  if (beam_n > 1) d.budget().set_quantile(0.995);   // a late frame holds a band of the scan a refresh longer: rarer than a CRT's
  d.set_config(own);
  if (g_session->own_clock) g_session->next_tick = 0;
  if (beam && beam_n)
    host::log("display: frame delay with the CRT beam simulator: about %d refreshes a frame (the game keeps its own clock), "
              "each V-Synced and handed over just in time, none waiting in line", beam_n);
  else if (beam)
    host::log("display: frame delay: the CRT beam simulator cannot run at %.3f Hz (not a whole 2 to 16 times 60 Hz)", refresh_hz);
  out.active = true;
  out.device_name = device;
  char status[200];
  std::snprintf(status, sizeof status, g_session->own_clock ? "On: frame delay at %.3f Hz on %s (60 Hz game, each frame into the next refresh it can reach)."
                                                            : "On: frame delay at %.3f Hz on %s.",
                refresh_hz, device.c_str());
  if (g_session->own_clock && beam_n <= 1)
    host::log("display: a fixed-refresh panel faster than 60 Hz: if G-Sync or FreeSync is on for it, use Display pacing > VRR instead (frame delay needs a fixed refresh)");
  out.status = status;
  host::log("display: %s", g_session->display.describe().c_str());
  host::log("display: frame delay from line %d; flips wait for line %d and may land until line %d of the next refresh",
            d.start_line(), d.window_start_line(), d.deadline_line());
  return out;
#endif
}

CrtStart crt_start(const CrtSettings& s, const std::string& log_dir) {
  CrtStart out;
  if (!s.enabled) { out.status = "Off."; return out; }
#ifndef MELEE_HAS_CRT
  (void)log_dir;
  out.status = "This build has no CRT support (the project's crt folder or Switchres was missing when it was built).";
  host::log("crt: %s", out.status.c_str());
  return out;
#else
  if (!g_session) g_session = new Session();
  g_session->own_clock = false;   // a CRT: one frame per refresh
  g_session->beam_n = 0;          // a tube scans by itself
  g_session->beam_lock_ok = g_session->locked = false;
  g_session->online_reserve = std::clamp(s.online_reserve, 1, 8);
  if (s.output == "mister") return mister_start(s, log_dir);
  crt::CrtDisplayConfig cfg;
  cfg.mode.width = 640;
  cfg.mode.height = s.interlaced ? 480 : 240;
  cfg.mode.interlaced = s.interlaced;
  cfg.mode.refresh_hz = 59.94;
  cfg.mode.super_width = s.super_width;
  cfg.mode.monitor = s.monitor;
  cfg.mode.display = s.display;
  cfg.mode.h_size = s.h_size;
  cfg.mode.h_shift = s.h_shift;
  cfg.mode.v_shift = s.v_shift;
  cfg.mode.log_path = log_dir + "crt_switchres.log";
  cfg.delay.top_overscan_lines = s.top_overscan;
  cfg.delay.bottom_overscan_lines = s.bottom_overscan;
  cfg.delay.flip_window_delay_lines = s.flip_delay;
  cfg.budget.quantile = s.quantile;
  // A frame may start up to 15 ms before its flip (the module's default is 12): at 59.94 Hz that
  // still starts after the earliest flip of the frame before, and a PC whose frame takes 12 to 15 ms
  // (the R7 240 machine in 1 vs 1) then flips in time instead of tearing every frame.
  cfg.budget.max_s = 0.015;
  host::set_exit_hook(restore_on_exit);   // a crash or an early end never leaves the CRT in this mode
  std::string error;
  host::log("crt: switching the CRT (%s, %s, monitor %s, display %s)", s.interlaced ? "480i" : "240p",
            s.super_width ? "super resolution" : "640 wide", s.monitor.c_str(), s.display.c_str());
  host::log_flush();
  if (!g_session->display.open(cfg, &error)) {
    out.status = "Off this session: " + error;
    host::log("crt: %s; CRT mode is off for this session", error.c_str());
    return out;
  }
  crt::FrameDelay& d = g_session->display.frame_delay();
  g_session->period = d.timing().period_s;
  const crt::ModeResult& m = g_session->display.mode();
  out.active = true;
  out.device_name = m.device_name;
  out.width = m.line.width;
  out.height = m.line.height;
  const crt::win32::AdapterLuid luid = g_session->display.adapter_luid();
  out.luid_low = luid.low;
  out.luid_high = luid.high;
  out.warning = g_session->display.primary_warning();
  // The launcher's font has no backslash: "display 2", not \\.\DISPLAY2.
  std::string display = m.device_name;
  const size_t digits = display.find_first_of("0123456789");
  if (digits != std::string::npos) display = "display " + display.substr(digits);
  char status[256];
  std::snprintf(status, sizeof status, "On: %dx%d%s at %.3f Hz on %s.", m.line.width, m.line.height, m.line.interlaced ? "i" : "p",
                1.0 / g_session->period, display.c_str());
  out.status = status;
  if (!out.warning.empty()) out.status += " It is not Windows' main display: make it the main display, or output can stop.";
  host::log("crt: %s", g_session->display.describe().c_str());
  host::log("crt: frame delay from line %d; flips wait for line %d and may land until line %d of the next field",
            d.start_line(), d.window_start_line(), d.deadline_line());
  if (!out.warning.empty()) host::log("crt: %s", out.warning.c_str());
  return out;
#endif
}

bool crt_live(CrtLive* out) {
#ifdef MELEE_HAS_CRT
  if (!g_session || !g_session->active() || !out) return false;
  crt::FrameDelay& d = g_session->delay();
  const crt::FrameDelayConfig& c = d.config();
  const crt::FrameDelayStats& s = d.stats();
  CrtLive l;
  l.interlaced = g_session->mister ? g_session->mister->modeline().interlaced() : g_session->display.mode().line.interlaced;
  l.active_lines = d.timing().active_lines;
  l.period_lines = d.timing().period_lines;
  l.top_hidden = c.top_overscan_lines;
  l.bottom_hidden = c.bottom_overscan_lines;
  l.flip_wait = c.flip_window_delay_lines;
  l.start_line = d.start_line();
  l.window_start_line = d.window_start_line();
  l.deadline_line = d.deadline_line();
  l.last_tear_line = s.last_tear_line;
  l.frames = s.frames;
  l.late = s.misses;
  l.visible_tears = s.visible_tears;
  l.late_starts = s.late_starts;
  l.budget_ms = d.budget().budget_s() * 1000.0;
  l.quantile = d.budget().config().quantile;
  l.mean_wait_ms = s.mean_window_wait_s() * 1000.0;
  *out = l;
  return true;
#else
  (void)out;
  return false;
#endif
}

void crt_tune(const CrtSettings& s) {
#ifdef MELEE_HAS_CRT
  if (!g_session || !g_session->active()) return;
  crt::FrameDelay& d = g_session->delay();
  crt::FrameDelayConfig c = d.config();
  c.top_overscan_lines = s.top_overscan;
  c.bottom_overscan_lines = s.bottom_overscan;
  c.flip_window_delay_lines = s.flip_delay;
  d.set_config(c);
  d.budget().set_quantile(s.quantile);
  g_session->online_reserve = std::clamp(s.online_reserve, 1, 8);
  host::log("crt: tuned: %d top and %d bottom hidden lines, flip wait %d lines, frame budget %.1f%%, online room for %d frames",
            d.config().top_overscan_lines, d.config().bottom_overscan_lines, d.config().flip_window_delay_lines, s.quantile * 100.0,
            g_session->online_reserve);
#else
  (void)s;
#endif
}

void crt_reset_stats() {
#ifdef MELEE_HAS_CRT
  if (!g_session || !g_session->active()) return;
  g_session->log_stats("crt: before a reset");
  g_session->delay().reset_stats();
#endif
}

void crt_begin_pacing() {
#ifdef MELEE_HAS_CRT
  if (g_vrr && g_vrr->running) {
    if (!g_priority) g_priority = crt::win32::begin_pacing_priority();
    host::set_frame_pacer(g_vrr);
    gx::set_present_pacer(g_vrr);
    return;
  }
  if (!g_session || !g_session->active()) return;
  if (!g_priority) g_priority = crt::win32::begin_pacing_priority();
  host::set_frame_pacer(g_session);
  gx::set_present_pacer(g_session);
#endif
}

void crt_stop() {
#ifdef MELEE_HAS_CRT
  if (g_vrr && g_vrr->running) {
    host::set_frame_pacer(nullptr);
    gx::set_present_pacer(nullptr);
    g_vrr->log_stats("vrr: session");
    g_vrr->log_landed("vrr: session");
    g_vrr->running = false;
    if (g_priority) { crt::win32::end_pacing_priority(g_priority); g_priority = nullptr; }
    return;
  }
  if (!g_session || !g_session->active()) return;
  host::set_frame_pacer(nullptr);
  gx::set_present_pacer(nullptr);
  g_session->log_stats("crt: session");
  g_session->log_mister();
  if (g_priority) { crt::win32::end_pacing_priority(g_priority); g_priority = nullptr; }
  if (g_session->mister) {
    g_session->mister->close();   // the MiSTer shows its own menu again
    g_session->mister.reset();
    host::log("crt: the MiSTer stream is closed");
    return;
  }
  g_session->display.close();
  host::log("crt: the desktop mode is back");
#endif
}

void crt_place_window(void* hwnd) {
#ifdef MELEE_HAS_CRT
  if (!g_session || !g_session->display.active() || g_session->mister || !hwnd) return;
  const std::string& name = g_session->display.mode().device_name;
  struct Find { std::wstring name; RECT rect{}; bool found = false; } find;
  find.name.assign(name.begin(), name.end());
  EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
    Find& f = *(Find*)data;
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(monitor, &info) && f.name == info.szDevice) { f.rect = info.rcMonitor; f.found = true; return FALSE; }
    return TRUE;
  }, (LPARAM)&find);
  if (!find.found) { host::log("crt: %s was not found among the monitors; the window stays where it is", name.c_str()); return; }
  SetWindowPos((HWND)hwnd, nullptr, find.rect.left, find.rect.top, find.rect.right - find.rect.left,
               find.rect.bottom - find.rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
#else
  (void)hwnd;
#endif
}

}  // namespace app
