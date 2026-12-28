// Groovy MiSTer output: the game's picture streamed over the network to a MiSTer running psakhis's
// Groovy core, which drives the CRT from its own analog output. No CRT Emudriver card is needed.
//
// Protocol (Main_MiSTer support/groovy/groovy.cpp and api/groovymister.cpp, UDP port 32100; all
// numbers little-endian):
//   CMD_CLOSE 1          [1]
//   CMD_INIT 2           [1] lz4 (0/1), [2] sound rate, [3] sound channels, [4] rgb mode (0 BGR888)
//   CMD_SWITCHRES 3      [1..8] pixel clock MHz (double), [9..24] h active/begin/end/total,
//                        v active/begin/end/total (u16), [25] interlace (0 progressive, 1 fields,
//                        2 interlaced from a whole-frame buffer)
//   CMD_GET_STATUS 5     [1]: answered by an ACK
//   CMD_BLIT_FIELD_VSYNC 7  [1..4] frame, [5] field, [6..7] vsync line; + [8..11] LZ4 size when
//                        compressed. The picture follows in 1472-byte datagrams (a shorter one ends it).
//   CMD_GET_VERSION 8    [1]: answered by one byte
//   ACK (13 bytes): frame echo u32, vcount echo u16, FPGA frame u32, FPGA vcount u16, status bits.
//
// Timing. The FPGA counts fields (its "frame") and lines (vcount; on an interlaced mode the frame's
// line numbers, so two per scanned line). Frame N of the stream is scanned in the FPGA's field N; the
// picture may arrive while that field is already scanning (the core reads it as it lands), so the
// send is the flip. MisterBeam turns the ACKs into a beam position for frame delay: "the line the
// FPGA will be on when a packet sent now arrives". Frame delay then plans and places each send
// exactly as it places a flip on a local CRT (crt/frame_delay.h), so both outputs behave the same.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "crt/beam.h"
#include "crt/crt_mode.h"
#include "crt/frame_budget.h"
#include "crt/frame_delay.h"
#include "crt/scan_timing.h"

namespace crt {
namespace mister {

constexpr uint16_t kPort = 32100;
constexpr int kChunk = 1472;   // the server takes any datagram shorter than this as a stream's last

enum Command : uint8_t {
  kClose = 1, kInit = 2, kSwitchres = 3, kAudio = 4, kGetStatus = 5, kBlitFieldVsync = 7, kGetVersion = 8,
};

struct Status {
  uint32_t frame_echo = 0;
  uint16_t vcount_echo = 0;
  uint32_t frame = 0;
  uint16_t vcount = 0;
  bool vram_ready = false, vram_end_frame = false, vram_synced = false, frameskip = false;
  bool vblank = false, field1 = false, audio = false, vram_queue = false;
};
Status parse_ack(const uint8_t ack[13]);

struct Modeline {
  double pclock_mhz = 0;
  uint16_t h_active = 0, h_begin = 0, h_end = 0, h_total = 0;
  uint16_t v_active = 0, v_begin = 0, v_end = 0, v_total = 0;   // frame lines (480/525 for 480i)
  uint8_t interlace = 0;       // as sent: 0 progressive, 2 interlaced from a whole-frame buffer
  bool interlaced() const { return interlace != 0; }
  double line_s() const { return pclock_mhz > 0 ? h_total / (pclock_mhz * 1e6) : 0; }
  double field_s() const { return line_s() * v_total / (interlaced() ? 2.0 : 1.0); }
  double field_hz() const { return field_s() > 0 ? 1.0 / field_s() : 0; }
  std::string describe() const;
};

// Packet builders (exposed for the tests).
void build_init(uint8_t out[5], bool lz4);
void build_switchres(uint8_t out[26], const Modeline& m);
// Returns the header length: 8 (raw) or 12 (LZ4).
int build_blit(uint8_t out[12], uint32_t frame, uint8_t field, uint16_t vsync_line, uint32_t lz4_size);

#ifdef _WIN32
// The modeline for the game's mode from Switchres' generator alone (its "dummy" display: no driver is
// touched), as GroovyMAME's MiSTer output does: the monitor preset and geometry as for a local CRT.
bool switchres_modeline(const ModeRequest& req, Modeline* out, std::string* error);
#endif

// Groovy MiSTers that answer on the local networks (CMD_GET_VERSION to every IPv4 broadcast address
// and to each host of the PC's /24 networks), as "a.b.c.d". Waits about `wait_s`.
std::vector<std::string> find(double wait_s = 0.5);

class Link;   // the UDP socket

// The FPGA's beam, from its ACKs, in frame-delay field lines.
class Beam final : public ScanlineSource {
 public:
  Beam(Link& link, Clock& clock, const Modeline& m);
  ~Beam() override;
  // Frame delay's view: the field line the FPGA is on when a packet sent now lands.
  ScanState read() override;
  ScanTiming timing() const { return timing_; }
  // Takes in every ACK that came; true if at least one did.
  bool poll();
  // Waits for an ACK; `received` is when it landed.
  bool wait_status(double seconds, double* received);
  void request_status();   // CMD_GET_STATUS: one more ACK, at once
  bool have_anchor() const { return have_anchor_; }
  // The stream frame to put on a picture sent now (the FPGA field it is scanned in), and the
  // vsync line to tag it with (where the header lands, in the FPGA's own vcount, for the echo).
  void target_for_send(double send_time, uint32_t* frame, uint16_t* vsync_line);
  // Learns from the FPGA's echo of a blit: its real position when the header landed.
  void note_echo(const Status& s);
  // The first line after vertical blanking, from status samples (where the FPGA's line 0 is
  // relative to its picture); called once while the mode settles. Returns a note for the log.
  std::string learn_picture_start(const std::vector<std::pair<int, bool>>& raw_line_vblank);
  void set_one_way_s(double s) { one_way_s_ = s; }
  double one_way_s() const { return one_way_s_; }
  void set_margin_s(double s) { margin_s_ = s; }
  const Status& last() const { return last_; }
  // Arrival errors of the blits so far (lines; + = later than planned), for the log.
  double mean_echo_error_lines() const { return echo_n_ ? echo_sum_ / echo_n_ : 0; }
  double worst_echo_error_lines() const { return echo_worst_; }
  long echoes() const { return echo_n_; }
  void reset_echo_stats() { echo_sum_ = 0; echo_worst_ = 0; echo_n_ = 0; }
  int raw_field_line(uint16_t vcount) const;   // the FPGA's vcount as a line of its field

 private:
  double raw_at(double t) const;   // FPGA field lines since its field 0, at time t (needs the anchor)
  void anchor(const Status& s, double received);
  bool poll_locked();
  struct Received { Status status; double time; };

  Link& link_;
  Clock& clock_;
  Modeline mode_;
  ScanTiming timing_;
  double field_lines_ = 0;     // lines per field, exact (262.5 for 480i)
  double line_s_ = 0;
  int picture_start_ = 0;      // FPGA field line of the first picture line
  double one_way_s_ = 0.0003;
  double margin_s_ = 0.0;
  bool have_anchor_ = false;
  double anchor_raw_ = 0, anchor_time_ = 0;   // raw position at a time
  double last_recv_ = 0;
  double last_request_ = 0;
  Status last_;
  // Planned arrivals by frame, for note_echo.
  struct Planned { uint32_t frame = 0; double raw = 0; };
  Planned planned_[8];
  int planned_at_ = 0;
  double echo_sum_ = 0, echo_worst_ = 0;
  long echo_n_ = 0;
  double window_min_ = 1e9;
  int window_n_ = 0;
  mutable std::mutex mutex_;
  std::mutex queue_mutex_;
  std::vector<Received> queue_;
  std::atomic<bool> stop_{false};
  std::thread receiver_;   // last: started once everything above exists
};

struct OutputConfig {
  std::string host;            // IPv4 address or name
  uint16_t port = kPort;
  bool lz4 = false;            // LZ4 the pictures: less on the wire, a little CPU before each send
  double margin_s = 0.0003;    // sent this much before the beam needs it, besides the network
  double settle_s = 1.5;       // after the mode change, black fields before the game's
  FrameDelayConfig delay;
  BudgetConfig budget;
};

// One session: the link, the mode, the beam model and frame delay over it.
class Output {
 public:
  Output(Clock& clock);
  ~Output();
  bool open(const OutputConfig& cfg, const Modeline& mode, std::string* error);
  void close();   // CMD_CLOSE: the MiSTer shows its own screen again
  bool active() const { return delay_ != nullptr; }
  FrameDelay& frame_delay() { return *delay_; }
  Beam& beam() { return *beam_; }
  const Modeline& modeline() const { return mode_; }
  int width() const { return mode_.h_active; }
  int height() const { return mode_.v_active; }   // what one picture holds (all 480 lines for 480i)
  std::string describe() const;
  // The finished picture (RGBA8, top row first), any size: fitted to the mode (nearest) and packed
  // (and compressed) for the next send. Call before the flip window; the send then only streams.
  void set_picture_rgba(const uint8_t* rgba, int w, int h, size_t pitch);
  // The flip: stream the packed picture now. False when nothing was packed.
  bool send_picture();
  // A black picture (startup, and the tests).
  void set_black();
  // Seconds the last send call took, for the log.
  double last_send_s() const { return last_send_s_; }
  long sent() const { return sent_; }
  long send_errors() const { return send_errors_; }

 private:
  Clock& clock_;
  OutputConfig cfg_;
  Modeline mode_;
  std::unique_ptr<Link> link_;
  std::unique_ptr<Beam> beam_;
  std::unique_ptr<FrameDelay> delay_;
  std::vector<uint8_t> packed_;   // BGR888, the mode's size
  std::vector<uint8_t> lz4_;
  size_t payload_ = 0;            // bytes to stream (raw or compressed)
  bool have_picture_ = false;
  double last_send_s_ = 0;
  long sent_ = 0, send_errors_ = 0;
  std::string note_;
};

}  // namespace mister
}  // namespace crt
