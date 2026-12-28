// Drives crt::mister::Output against fake_groovy as the game's loop would: frame delay plans each
// start, work takes 3-7 ms, the picture is packed, the send waits for the hidden window.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <thread>
#include <vector>
#include "crt/groovy_mister.h"

int main(int argc, char** argv) {
  using namespace crt;
  const int pic_start = argc > 1 ? atoi(argv[1]) : 0;
  const bool interlaced = argc > 2 ? atoi(argv[2]) != 0 : true;
  const bool lz4 = argc > 3 ? atoi(argv[3]) != 0 : false;
  (void)pic_start;
  StdClock clock;
  mister::Modeline m;
  if (interlaced) { m.pclock_mhz = 12.336; m.h_active = 640; m.h_begin = 664; m.h_end = 724; m.h_total = 784;
                    m.v_active = 480; m.v_begin = 488; m.v_end = 494; m.v_total = 525; m.interlace = 2; }
  else { m.pclock_mhz = 12.336; m.h_active = 640; m.h_begin = 664; m.h_end = 724; m.h_total = 784;
         m.v_active = 240; m.v_begin = 244; m.v_end = 247; m.v_total = 262; m.interlace = 0; }
  mister::OutputConfig cfg;
  cfg.host = "127.0.0.1";
  cfg.lz4 = lz4;
  cfg.settle_s = 1.5;
  mister::Output out(clock);
  std::string err;
  if (!out.open(cfg, m, &err)) { printf("open failed: %s\n", err.c_str()); return 1; }
  printf("%s\none way now %.3f ms\n", out.describe().c_str(), out.beam().one_way_s() * 1e3);
  FrameDelay& d = out.frame_delay();
  std::mt19937 rng(1);
  std::uniform_real_distribution<double> work(0.003, 0.007);
  std::vector<uint8_t> rgba(640 * 480 * 4);
  for (int i = 0; i < 360; ++i) {
    Slot s = d.begin_frame();
    const double w = work(rng);
    const double until = clock.now() + w;
    while (clock.now() < until) {}
    for (size_t k = 0; k < rgba.size(); k += 4) rgba[k] = uint8_t(i + k / 2560);
    out.set_picture_rgba(rgba.data(), 640, 480, 640 * 4);
    const double ready = clock.now();
    d.wait_for_flip_window(s);
    const double flip = clock.now();
    out.send_picture();
    WorkSample ws; ws.sim_s = ready - s.start_time; ws.other_s = 0;
    d.end_frame(s, ws, flip);
  }
  const auto& st = d.stats();
  printf("frames %ld misses %ld resyncs %ld beam_errors %ld | budget %.2f ms start line %d | echoes %ld mean err %.2f worst %.2f lines | one way %.3f ms | send %.2f ms\n",
         st.frames, st.misses, st.resyncs, st.beam_errors, d.budget().budget_s() * 1e3, d.start_line(), out.beam().echoes(),
         out.beam().mean_echo_error_lines(), out.beam().worst_echo_error_lines(), out.beam().one_way_s() * 1e3, out.last_send_s() * 1e3);
  out.close();
  return 0;
}
