// input_timing.h: the controller-read-to-present line. g++ -std=c++20 -Iruntime/host tests/input_timing_test.cpp
#include "input_timing.h"
#include <cmath>
#include <cstdlib>
using namespace host;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

int main() {
  input_timing::Spread s;
  for (int i = 0; i < 100; ++i) s.add(i < 95 ? 2.05 : 8.05);
  s.add(120.0);   // past the table
  CHECK(s.count() == 101 && std::fabs(s.at(0.5) - 2.1) < 1e-9 && std::fabs(s.at(0.99) - 8.1) < 1e-9 && s.worst() == 120.0 && s.at(1.0) == 120.0);

  input_timing::Match m;
  double t = 100.0;
  auto show = [&](uint32_t scene, uint32_t mf, double read_to_present, int delay, int presents) {
    TickTiming tick{t, t + 0.0002, t + 0.0003, 0.5};
    std::string line = m.frame(tick, scene, mf, delay);
    for (int p = 0; p < presents; ++p) { m.present_begin(tick.pad + read_to_present + p * 0.003); m.present_end(tick.pad + read_to_present + p * 0.003 + 0.0001); }
    t += 1.0 / 60.0;
    return line;
  };
  for (int i = 0; i < 300; ++i) CHECK(show(0x0100, 0, 0.009, 0, 1).empty());          // menus: not counted
  for (uint32_t f = 1; f <= 600; ++f) CHECK(show(0x0202, f, 0.004, 2, 3).empty());     // only the first of three presents
  for (int i = 0; i < 200; ++i) CHECK(show(0x0202, 600, 0.030, 2, 1).empty());         // paused: not counted
  for (uint32_t f = 601; f <= 700; ++f) CHECK(show(0x0202, f, 0.004, 2, 0).empty());   // hidden, nothing presented
  std::string line = show(0x0203, 0, 0.004, 0, 1);
  std::printf("%s\n", line.c_str());
  CHECK(has(line, "4.00 ms on average") && has(line, "over 600 frames") && has(line, "worst 4.0") && has(line, "present call 0.10 ms"));
  CHECK(has(line, "late 0.20 ms") && has(line, "start to read 0.10 ms") && has(line, "report 0.50 ms old") && has(line, "offline delay 2 frames"));
  // The next match starts empty, a rematch in the same scene ends the one before it, a very short one has no line.
  for (uint32_t f = 1; f <= 200; ++f) show(0x0202, f, 0.002, 0, 1);
  line = show(0x0202, 1, 0.002, 0, 1);
  CHECK(has(line, "2.00 ms on average") && has(line, "over 200 frames") && !has(line, "offline"));
  CHECK(m.finish().empty());
  std::printf("input timing: %d checks passed\n", checks);
}
