// The CRT beam simulator's renderer-independent part (runtime/gx/beam_sim.h, beam_schedule.h, beam_shader.h): which
// displays it runs on, the schedule of its refreshes, the constants, and the shader's light arithmetic mirrored
// in C++ (float, as the GPU computes it): the new constant form gives the old shader's numbers bit for
// bit, and the light over a cycle is the picture's light at every row.
//   g++ -std=c++17 -Iruntime/gx tests/beam_sim_test.cpp -o beam_sim_test && ./beam_sim_test   (from src/port)
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include "beam_schedule.h"

using namespace gx;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// The shader's overlap (INTERVAL_OVERLAP), per channel.
static float overlap(float a0, float a1, float b0, float b1) { return std::max(0.0f, std::min(a1, b1) - std::max(a0, b0)); }

// The light this refresh emits at a row (tube 0..1), linear, before the curve back to the display: the
// shader before 2026-12-20 (old) and with the scan constants (new).
static float lit_old(float tube, float n, float k, float l_now, float l_old) {
  const float tube_frame = tube * n, f_start = k, f_end = k + 1.0f;
  return overlap(tube_frame, tube_frame + l_now, f_start, f_end) + overlap(tube_frame - n, tube_frame - n + l_old, f_start, f_end);
}
static float lit_new(float tube, const BeamConstants& c, float l_now, float l_old) {
  const float n = c.beam[0], k = c.beam[1];
  const float shifted = tube + c.scan[2];   // the shader's frac(tube + scan.z)
  tube = shifted - std::floor(shifted);
  const float tube_frame = tube * n, f_start = k, f_end = k + 1.0f;
  // The previous frame's light a refresh, for refreshes held since (l_old is over its whole cycle).
  const float r_old = l_old / c.scan[3], held = (float)c.mode[2];
  const float left = std::max(0.0f, std::max(0.0f, tube * c.scan[3] + c.scan[1] + l_old) + held * (r_old - 1.0f));
  return overlap(tube_frame, tube_frame + l_now, f_start, f_end) + overlap(0.0f, left, f_start, f_end);
}
// The whole of a refresh from the light a refresh (r = linear colour * gain).
static float lit(float tube, const BeamConstants& c, float r_now, float r_old) {
  const float n = c.beam[0], k = c.beam[1];
  const float l_now = r_now * n, l_old = r_old * c.scan[3];
  if (c.mode[1]) {
    const float owed = std::max(0.0f, tube * n - n + l_now);
    return std::max(0.0f, std::min(k + 1, owed + r_now * (k + 1)) - std::min(k, owed + r_now * k));
  }
  const float left = std::max(0.0f, std::max(0.0f, tube * c.scan[3] + c.scan[1] + l_old) + c.mode[2] * (r_old - 1.0f));
  return overlap(tube * n, tube * n + l_now, k, k + 1) + overlap(0.0f, left, k, k + 1);
}

// A game on its own clock (input read, work, a picture for the GPU) and a display with the presenter's thread.
// heavy: the share of frames that take 4 to 8 ms longer, as rollbacks do.
// steady: Beam timing's; lock: the game follows the display. jitter: how late the presenter's thread is let through (up
// to, seconds); lost: the share of refreshes that go by without one of ours.
struct Played { long uneven = 0; int n = 0, longest = 0, shortest = 99; double repeats = 0, latency = 0, late = 0; bool reused = false, backwards = false; };
static Played play(double hz, double game, bool delay, double heavy, bool steady = false, bool lock = false, double jitter = 0.00005, double lost = 0) {
  std::mt19937 rng(1);
  std::uniform_real_distribution<double> u(0, 1);
  BeamSchedule s;
  s.reset();
  s.steady = steady;
  RefreshClock clock;
  clock.start(1 / hz);
  double trim = 0;
  int before = 0;
  Played r;
  r.n = beam_frames_per_hz(hz);
  const double period = 1 / hz;
  double tick = 0.0031, move = 0, planned = 0, input = 0, sent = 0;
  double done[kBeamPictures] = {}, read[kBeamPictures] = {};
  long id[kBeamPictures] = {}, frames = 0, last = -1, late = 0, fresh = 0;
  int drawing[3] = {-1, -1, -1};   // what the last refreshes read
  auto frame = [&] {
    planned = tick + (delay ? s.spare_s() : 0);
    input = std::max(planned, sent);
    if (input > planned + 1e-9) ++late;
    sent = input + 0.002 + 0.001 * u(rng) + (u(rng) < heavy ? 0.004 + 0.004 * u(rng) : 0);
  };
  frame();
  for (long j = 1; j * period < 60; ++j) {
    if (lost > 0 && u(rng) < lost) continue;
    const double seen = j * period + jitter * u(rng), now = steady ? clock.add(seen) : seen;
    while (sent <= seen) {
      const int i = s.compose_target();
      for (int d : drawing) r.reused |= i == d;
      done[i] = sent + 0.0015 * (0.8 + 0.4 * u(rng));
      read[i] = input;
      id[i] = ++frames;
      s.publish(i, sent, planned, tick);
      tick += (lock ? r.n * period + trim : game) + move;
      move = 0;
      frame();
    }
    BeamShow o;
    if (!s.next(now, period, tick, r.n, true, [&](int i) { return done[i] <= seen; }, &o)) continue;
    if (lock && s.wait_s() > -1) trim = std::clamp(0.01 * (s.wait_s() - 0.3 * period), -3e-5, 3e-5);
    move += o.clock_shift * period;
    drawing[2] = drawing[0]; drawing[0] = o.cur; drawing[1] = o.prev;
    if (o.k) continue;
    if (now > 2 && before && o.n != before) ++r.uneven;
    before = o.n;
    if (now > 2) { r.longest = std::max(r.longest, o.n); r.shortest = std::min(r.shortest, o.n); }
    if (!o.fresh) continue;
    r.backwards |= id[o.cur] <= last;
    last = id[o.cur];
    r.latency += now + period - read[o.cur];
    ++fresh;
  }
  r.latency /= fresh;
  r.repeats = 100.0 * s.repeats / s.cycles;
  r.late = 100.0 * late / frames;
  return r;
}

int main() {
  // ---- displays: a whole 2..16 times 60 Hz, within 1.5%
  CHECK(beam_frames_per_hz(120.0) == 2);
  CHECK(beam_frames_per_hz(119.88) == 2);
  CHECK(beam_frames_per_hz(180.0) == 3);
  CHECK(beam_frames_per_hz(239.76) == 4);
  CHECK(beam_frames_per_hz(240.0) == 4);
  CHECK(beam_frames_per_hz(299.97) == 5);
  CHECK(beam_frames_per_hz(300.0) == 5);
  CHECK(beam_frames_per_hz(360.0) == 6);
  CHECK(beam_frames_per_hz(480.0) == 8);
  CHECK(beam_frames_per_hz(540.0) == 9);
  CHECK(beam_frames_per_hz(960.0) == 16);
  CHECK(beam_frames_per_hz(60.0) == 0);     // one refresh a frame: nothing to scan with
  CHECK(beam_frames_per_hz(75.0) == 0);
  CHECK(beam_frames_per_hz(100.0) == 0);
  CHECK(beam_frames_per_hz(144.0) == 0);    // 2.4 refreshes a frame
  CHECK(beam_frames_per_hz(165.0) == 0);
  CHECK(beam_frames_per_hz(175.0) == 0);
  CHECK(beam_frames_per_hz(200.0) == 0);
  CHECK(beam_frames_per_hz(1020.0) == 0);   // 17
  CHECK(beam_frames_per_hz(0.0) == 0);

  // ---- the schedule (beam_schedule.h), as the renderers' thread drives it, against made-up games
  {
    BeamSchedule s;
    s.reset();
    BeamShow o;
    auto yes = [](int) { return true; };
    CHECK(!s.next(0.001, 1 / 300.0, 0, 5, false, yes, &o));          // nothing yet
    s.publish(s.compose_target(), 0.002, 0, 0);
    CHECK(!s.next(0.003, 1 / 300.0, 0, 5, false, [](int) { return false; }, &o));   // the GPU still at it
    CHECK(s.next(0.006, 1 / 300.0, 0, 5, false, yes, &o));
    CHECK(o.fresh && o.k == 0 && o.n == 5 && o.cur == o.prev);        // the first picture: no older one
    const int first = o.cur;
    for (int k = 1; k < 5; ++k) CHECK(s.next(0.006 + k / 300.0, 1 / 300.0, 0, 5, false, yes, &o) && o.k == k && !o.fresh);
    CHECK(s.next(0.006 + 5 / 300.0, 1 / 300.0, 0, 5, false, yes, &o) && o.k == 0 && !o.fresh);   // no new one: scanned again, whole
    CHECK(s.repeats == 1 && o.cur == first && o.prev == first);
  }
  for (double hz : {119.88, 120.0, 180.0, 240.0, 300.03, 360.0, 480.0, 540.0})
    for (double game : {0.016683, 0.016667})
      for (bool delay : {false, true}) {
        const Played calm = play(hz, game, delay, 0.0), rolling = play(hz, game, delay, 0.3);
        // The game is never late for its own tick because of the display, whatever the display does.
        // (120 Hz with frame delay: LCD protection moves the clock by half a frame twice a minute; that frame starts late.)
        const double moved = calm.n == 2 && delay ? 0.1 : 0;
        CHECK(calm.late <= moved && rolling.late < 0.05 + moved);
        CHECK(!calm.reused && !rolling.reused && !calm.backwards && !rolling.backwards);
        CHECK(calm.repeats < 0.6 && rolling.repeats < 1.5);           // percent of the cycles
        CHECK(calm.longest <= calm.n + 1 && calm.shortest >= calm.n - 1);
        if (delay) CHECK(calm.latency < play(hz, game, false, 0.0).latency);
        if (game == 0.016683)
          std::printf("%6.2f Hz%s: %.2f%% of cycles repeated, %.1f ms from input to the refresh; with 30%% of frames 4 to 8 ms longer %.2f%%, %.1f ms\n",
                      hz, delay ? ", frame delay" : "             ", calm.repeats, calm.latency * 1e3, rolling.repeats, rolling.latency * 1e3);
      }

  // ---- Beam timing > Steady: every cycle N refreshes, also when refreshes are lost or the thread is let through late
  for (double hz : {119.88, 120.0, 180.0, 240.0, 300.03, 360.113, 480.0, 540.0})
    for (bool delay : {false, true})
      for (double heavy : {0.0, 0.3}) {
        const double period = 1 / hz;
        const Played online = play(hz, 0.016683, delay, heavy, true), rough = play(hz, 0.016683, delay, heavy, true, false, 0.9 * period, 0.02),
                     locked = play(hz, 0.016667, delay, heavy, true, true), stretch = play(hz, 0.016683, delay, heavy);
        const int swap = online.n % 2 ? 0 : 1;   // LCD protection's one refresh, about every 17 s
        for (const Played* p : {&online, &rough, &locked}) {
          CHECK(p->longest <= p->n + swap && p->shortest >= p->n - swap);
          CHECK(p->uneven <= (swap ? 10 : 0));
          CHECK(!p->reused && !p->backwards);
        }
        // Online the clocks pass each other once in a while: a picture shown twice each time, hardly more.
        const double drift = 100.0 * std::fabs(online.n * period / 0.016683 - 1);
        CHECK(online.repeats <= drift + (heavy > 0 ? 1.5 : 0.3));
        CHECK(locked.repeats <= (heavy > 0 ? 1.5 : delay ? 0.6 : 0.3));   // frame delay: as Stretch above
        CHECK(locked.late < 0.2);
        std::printf("steady %7.3f Hz%s%s: online %.2f%% repeated, %.1f ms (stretch %.1f, %ld uneven); rough %.2f%%, %.1f ms; following the display %.2f%%, %.1f ms\n",
                    hz, delay ? ", frame delay" : "", heavy > 0 ? ", rollbacks" : "", online.repeats, online.latency * 1e3, stretch.latency * 1e3, stretch.uneven,
                    rough.repeats, rough.latency * 1e3, locked.repeats, locked.latency * 1e3);
      }
  // Presents that come back at once are noticed; a display that holds them, let through roughly, is not taken for one.
  {
    RefreshClock fast, held;
    fast.start(1 / 360.0); held.start(1 / 360.0);
    std::mt19937 rng(2);
    std::uniform_real_distribution<double> u(0, 1);
    for (int i = 1; i < 2000; ++i) fast.add(1 + i * 0.0002);
    for (int i = 1; i < 200000; ++i) held.add(1 + (i + (u(rng) < 0.01 ? 2.5 : 0.8) * u(rng)) / 360.0);
    CHECK(fast.unpaced() && !held.unpaced());
  }

  // ---- constants
  {
    const float pic[4] = {80, 0, 1760, 1440};
    const BeamConstants k = beam_constants(pic, 5, 5, 3, 70, 2.4f, 1);
    CHECK(k.pic[0] == 80 && k.pic[2] == 1760 && k.pic[3] == 1440);
    CHECK(k.beam[0] == 5.0f && k.beam[1] == 3.0f && std::fabs(k.beam[2] - 0.7f) < 1e-6f && k.beam[3] == 2.4f);
    CHECK(k.mode[0] == 1);
    CHECK(k.scan[0] == 0.0f && k.scan[1] == -5.0f);
    CHECK(beam_constants(pic, 5, 5, 0, 500, 2.2f, 9).beam[2] == 1.0f);   // gain kept to 10..100%
    CHECK(beam_constants(pic, 5, 5, 0, 1, 2.2f, 0).beam[2] == 0.1f);
    CHECK(beam_constants(pic, 5, 5, 0, 70, 2.2f, 9).mode[0] == 4);
    CHECK(beam_constants(pic, 5, 5, 0, 70, 2.2f, 0).mode[0] == 0);    // no scan (RetroArch's SCAN_DIRECTION 0)
    CHECK(beam_constants(pic, 5, 5, 0, 70, 2.2f, -3).mode[0] == 0);
    CHECK(k.scan[2] == 0.0f);                                        // the scan starts at the top unless asked
    CHECK(std::fabs(beam_constants(pic, 5, 5, 0, 70, 2.2f, 1, 25).scan[2] - 0.25f) < 1e-7f);
    CHECK(beam_constants(pic, 5, 5, 0, 70, 2.2f, 1, 300).scan[2] == 0.99f);
  }

  // ---- the light: new form == old shader, bit for bit; conserved over a cycle at every row
  int compared = 0;
  double worst = 0;
  for (int n = 2; n <= 16; ++n)
    for (int g = 0; g < 3; ++g) {
      const int gain_pct = g == 0 ? 30 : g == 1 ? 70 : 100;
      const float pic[4] = {0, 0, 640, 480};
      for (int row = 0; row < 480; row += 7) {
        const float tube = (row + 0.5f) / 480.0f;
        for (int level = 0; level <= 255; level += 15) {
          const float scale = n * (gain_pct / 100.0f);
          const float l = std::pow(level / 255.0f, 2.4f) * scale;            // the light one frame owes the pixel
          const float l_other = std::pow(((level * 7) % 256) / 255.0f, 2.4f) * scale;
          float total = 0;
          for (int k = 0; k < n; ++k) {
            const BeamConstants c = beam_constants(pic, n, n, k, gain_pct, 2.4f, 1);
            const float a = lit_old(tube, (float)n, (float)k, l, l_other), b = lit_new(tube, c, l, l_other);
            CHECK(std::memcmp(&a, &b, sizeof a) == 0);
            ++compared;
            // A steady picture (this frame's light = the previous frame's): the light over one cycle.
            const float s = lit_new(tube, c, l, l);
            CHECK(s <= 1.0f + 1e-6f);                         // a refresh never owes more than full light
            total += s;
          }
          worst = std::max(worst, (double)std::fabs(total - l));
        }
      }
    }
  CHECK(worst < 1e-4);
  // A scan that starts lower (RetroArch's POS_MOD) moves where the light goes, not how much.
  double worst_pos = 0;
  for (int n = 2; n <= 16; ++n)
    for (int pos : {5, 25, 50, 95}) {
      const float pic[4] = {0, 0, 640, 480};
      for (int row = 0; row < 480; row += 13)
        for (int level = 0; level <= 255; level += 51) {
          const float tube = (row + 0.5f) / 480.0f, l = std::pow(level / 255.0f, 2.4f) * n * 0.7f;
          float total = 0;
          for (int k = 0; k < n; ++k) total += lit_new(tube, beam_constants(pic, n, n, k, 70, 2.4f, 1, pos), l, l);
          worst_pos = std::max(worst_pos, (double)std::fabs(total - l));
        }
    }
  CHECK(worst_pos < 1e-4);
  // No scan: every row at the scan's start (tube 0): the same light over a cycle, all of it from the cycle's start.
  {
    const float pic[4] = {0, 0, 640, 480};
    double worst_off = 0;
    for (int n = 2; n <= 16; ++n)
      for (int level = 0; level <= 255; level += 15) {
        const float l = std::pow(level / 255.0f, 2.4f) * n * 0.7f;
        float total = 0, first = lit_new(0.0f, beam_constants(pic, n, n, 0, 70, 2.4f, 0), l, l);
        for (int k = 0; k < n; ++k) total += lit_new(0.0f, beam_constants(pic, n, n, k, 70, 2.4f, 0), l, l);
        worst_off = std::max(worst_off, (double)std::fabs(total - l));
        CHECK(first == std::min(l, 1.0f));   // the first refresh is lit first
      }
    CHECK(worst_off < 1e-4);
  }
  // LCD protection: over a minute, the refreshes a row is lit on fall on both signs of the screen's drive evenly
  // for an even N, asked for about every 17 s; never asked for with an odd N.
  for (int n = 2; n <= 16; ++n) {
    BeamHistory h;
    long refresh = 0, odd = 0, swaps = 0;
    const int cycles = 6000;
    for (int i = 0; i < cycles; ++i) {
      const bool swap = h.swap_due();
      const int len = n + (swap ? 1 : 0);
      swaps += swap;
      odd += refresh & 1;
      refresh += len;
      h.cycle_length(len);
    }
    CHECK(n % 2 ? swaps == 0 : swaps >= 5 && swaps <= 7);
    CHECK(std::labs(2 * odd - cycles) <= 1000);
  }
  // A cycle a refresh longer or shorter: what the previous frame has left is what its own cycle did not show, so
  // every frame's light is whole (each frame bright alone among black ones).
  {
    const float pic[4] = {0, 0, 640, 480};
    BeamHistory h;
    CHECK(h.cycle_length(5) == 5 && h.cycle_length(6) == 5 && h.cycle_length(5) == 6);
    const int seq[] = {5, 6, 5, 4, 5};
    double worst_len = 0;
    for (int f = 0; f < 4; ++f)
      for (int row = 0; row < 480; row += 7) {
        const float tube = (row + 0.5f) / 480.0f;
        float total = 0;
        for (int k = 0; k < seq[f]; ++k) total += lit_new(tube, beam_constants(pic, seq[f], 5, k, 70, 2.2f, 1), seq[f] * 0.7f, 0);
        for (int k = 0; k < seq[f + 1]; ++k)
          total += lit_new(tube, beam_constants(pic, seq[f + 1], seq[f], k, 70, 2.2f, 1), 0, seq[f] * 0.7f);
        worst_len = std::max(worst_len, (double)std::fabs(total - seq[f] * 0.7f));
      }
    CHECK(worst_len < 1e-4);
    // 120 Hz: the frame before a shorter cycle (LCD protection's one refresh, or back to 2 after 3) has less
    // room for what is left of its light. White loses some at the very bottom, for that one frame.
    const int pairs[4][2] = {{2, 1}, {1, 2}, {2, 3}, {3, 2}};
    const double most[4] = {0.29, 1e-4, 1e-4, 0.05};
    for (int p = 0; p < 4; ++p) {
      const int a = pairs[p][0], b = pairs[p][1];
      const float light = a * 0.7f;
      double lost = 0;
      for (int row = 0; row < 480; ++row) {
        const float tube = (row + 0.5f) / 480.0f;
        float total = 0;
        for (int k = 0; k < a; ++k) total += lit_new(tube, beam_constants(pic, a, 2, k, 70, 2.2f, 1), light, 0);
        for (int k = 0; k < b; ++k) total += lit_new(tube, beam_constants(pic, b, a, k, 70, 2.2f, 1), 0, light);
        lost = std::max(lost, std::fabs(1.0 - total / light));
      }
      std::printf("120 Hz, a cycle of %d then %d: white loses up to %.0f%% of one frame's light\n", a, b, lost * 100);
      CHECK(lost < most[p]);
    }
  }
  // The game late: a cycle, H refreshes held, then the next frame's cycle (of any length). Every row gets the same
  // light a refresh as without the hitch, whenever it ends; no held refresh is dark, and none is over full light.
  {
    const float pic[4] = {0, 0, 640, 480};
    double worst_held = 0, darkest = 9, most_lost = 0;
    long cases = 0, full = 0;
    float dimmest = 1;
    for (int n : {2, 4, 5, 8})
      for (int next : {1, 2, n})
        for (int held : {1, 2, 3, 7, 40})
          for (int pct : {40, 70, 100})
            for (int row = 0; row < 480; row += 23)
              for (int level = 30; level <= 255; level += 45) {
                const float tube = (row + 0.5f) / 480.0f, r = std::pow(level / 255.0f, 2.2f) * pct / 100.0f;
                double total = 0;
                for (int k = 0; k < n; ++k) total += lit(tube, beam_constants(pic, n, n, k, pct, 2.2f, 1), r, 0);
                for (int k = 0; k < held; ++k) {
                  const float now = lit(tube, beam_hold_constants(pic, n, k, pct, 2.2f, 1, 0), r, r);
                  CHECK(now <= 1.0f + 1e-5f);
                  darkest = std::min(darkest, (double)now / r);
                  total += now;
                }
                for (int k = 0; k < next; ++k) total += lit(tube, beam_constants(pic, next, n, k, pct, 2.2f, 1, 0, held), 0, r);
                // What the old frame still owes must fit in the next cycle, at full light. A catch-up cycle of a
                // refresh or two has no room for all of a near-white low in the picture: lost, for that one frame.
                const float owed = std::max(0.0f, tube * n - n + r * n) + held * (r - 1);
                ++cases;
                const double off = std::fabs(total - r * (n + held));
                if (owed <= next) worst_held = std::max(worst_held, off / (r * (n + held)));
                else { ++full; most_lost = std::max(most_lost, off - (owed - next)); dimmest = std::min(dimmest, r); }
              }
    std::printf("held refreshes: light within %.2g%% of the picture's, darkest %.3f of it; %ld of %ld cases too bright to fit a short cycle (from %.2f of full light)\n",
                worst_held * 100, darkest, full, cases, dimmest);
    CHECK(most_lost < 1e-4);
    CHECK(darkest > 0.999);
    const BeamConstants k = beam_hold_constants(pic, 5, 3, 100, 2.2f, 1, 0);
    CHECK(k.mode[1] == 1 && k.beam[1] == 3 && k.scan[3] == 5);
    CHECK(worst_held < 1e-4);
  }
  // RetroArch's curve at its default 2.4 is sRGB's: on an sRGB screen, 8-bit steps included, every shade from 20 up is
  // within 4% of the gain at every row.
  {
    auto to_light = [](float c) { return c > 0.04045f ? std::pow((c + 0.055f) / 1.055f, 2.4f) : c / 12.92f; };
    auto to_shade = [](float l) { return std::clamp(std::min(std::max(0.0031308f * 12.92f, l * 12.92f), std::pow(l, 1 / 2.4f) * 1.055f - 0.055f), 0.0f, 1.0f); };
    double lo = 9, hi = 0;
    for (int row = 0; row < 480; row += 7)
      for (int level = 20; level <= 255; ++level) {
        const float pic[4] = {0, 0, 640, 480}, tube = (row + 0.5f) / 480.0f, light = to_light(level / 255.0f);
        double seen = 0;
        for (int k = 0; k < 5; ++k)
          seen += to_light(std::round(to_shade(lit(tube, beam_constants(pic, 5, 5, k, 70, 2.4f, 1), light * 0.7f, light * 0.7f)) * 255.0f) / 255.0f);
        const double part = seen / 5 / light;
        lo = std::min(lo, part); hi = std::max(hi, part);
      }
    std::printf("shades on an sRGB screen: %.3f to %.3f of the picture's light (gain 0.700)\n", lo, hi);
    CHECK(lo > 0.672 && hi < 0.728);
  }
  std::printf("%d refresh/row/level cases compared with the old shader; light over a cycle within %.2g of the picture's\n", compared, worst);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
