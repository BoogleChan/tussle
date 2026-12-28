// For working on the search: at a frame it couldn't do, how far back must the true inputs go in for it to fit, and which part
// of them? swap LIBRARY ISO CLUES FOUND TRUTH FRAME PLAYER
#include "match.h"
using namespace engine;
static Match g; static std::vector<Input> f, t; static std::map<int, uint32_t> seeds; static int F, K, g_n; static char** g_v;
static void body() {
  std::vector<StateP> s(F + 1);
  for (int i = 1; i <= F; ++i) { if (i > F - 80) s[i] = keep(); step(Pair{{f[2 * i], f[2 * i + 1]}, seeds.count(i - 123) ? seeds[i - 123] : 0}); }
  if (std::getenv("VSLP_SEEDS")) {   // what other random seeds give
    std::map<std::string, int> n;
    for (int d = -200; d <= 200; ++d) {
      go_to(s[F]); Pair p{{f[2 * F], f[2 * F + 1]}, after(s[F]->seed, d)}; const Result r = step(p);
      char w[200]; std::snprintf(w, sizeof w, "%d %.5f %.5f %+.0f %.4f | %d %.5f %.5f, fit %d %d", r.p[0].action, r.p[0].x, r.p[0].y, r.p[0].facing, r.p[0].percent, r.p[1].action, r.p[1].x, r.p[1].y, same(r.p[0], g.clue(F, 0)), same(r.p[1], g.clue(F, 1))); ++n[w];
    }
    for (auto& [a, b] : n) std::printf("%4d times %s\n", b, a.c_str());
    for (int k = 0; k < 2; ++k) { const Clue& c = g.clue(F, k); std::printf("clue %d %.5f %.5f %+.0f %.4f\n", c.action, c.x, c.y, c.facing, c.percent); }
    return;
  }
  // part: bits 1 stick x, 2 stick y, 4 C-stick, 8 buttons, 16 trigger
  auto run_from = [&](int b, int e, int part, bool say) {
    go_to(s[b]);
    for (int i = b; i <= F; ++i) {
      Pair p{{f[2 * i], f[2 * i + 1]}, seeds.count(i - 123) ? seeds[i - 123] : 0}; Input& q = p.p[K]; const Input& w = t[2 * i + K];
      if (i <= e) { if (part & 1) q.x = w.x; if (part & 2) q.y = w.y; if (part & 4) { q.cx = w.cx; q.cy = w.cy; } if (part & 8) q.buttons = w.buttons; if (part & 16) q.trigger = w.trigger; }
      const Result r = step(p);
      const bool ok = same(r.p[K], g.clue(i, K)) && (i == F || same(r.p[1 - K], g.clue(i, 1 - K)));
      if (!ok) { if (say) std::printf("  breaks at %d: P%d %d %.5f %.5f, clue %d %.5f %.5f\n", i - 123, K + 1, r.p[K].action, r.p[K].x, r.p[K].y, g.clue(i, K).action, g.clue(i, K).x, g.clue(i, K).y); return false; }
    }
    return true;
  };
  if (g_n > 8) {   // or: START END x y cx cy trigger buttons(hex) in their place
    int b = F;   // several of them, one after another
    for (char** v = g_v + 8; v + 8 <= g_v + g_n; v += 8) {
      b = std::min(b, std::atoi(v[0]) + 123);
      for (int i = std::atoi(v[0]) + 123; i <= std::min(std::atoi(v[1]) + 123, F); ++i) { Input& q = f[2 * i + K]; q.x = (int8_t)std::atoi(v[2]); q.y = (int8_t)std::atoi(v[3]); q.cx = (int8_t)std::atoi(v[4]); q.cy = (int8_t)std::atoi(v[5]); q.trigger = (uint8_t)std::atoi(v[6]); q.buttons = (uint16_t)std::strtol(v[7], nullptr, 16); }
    }
    if (run_from(b, F, 0, true)) std::printf("  fits\n");
    return;
  }
  // The other player's true inputs, or both's: for a hit that depends on them.
  for (int who : {2, 1}) for (int b = F; b > F - 79 && b > 0; --b) {
    go_to(s[b]); bool ok = true; Result r;
    for (int i = b; i <= F && ok; ++i) {
      Pair p{{f[2 * i], f[2 * i + 1]}, seeds.count(i - 123) ? seeds[i - 123] : 0};
      p.p[1 - K] = t[2 * i + 1 - K]; if (who == 2) p.p[K] = t[2 * i + K];
      r = step(p); ok = same(r.p[0], g.clue(i, 0)) && same(r.p[1], g.clue(i, 1));
    }
    if (ok) { std::printf("with %s true inputs from %d on it fits\n", who == 2 ? "both players'" : "the other player's", b - 123); break; }
  }
  for (int b = F; b > F - 79 && b > 0; --b) if (run_from(b, F, 31, false)) {
    std::printf("the true inputs from %d on fit (%d back)\n", b - 123, F - b);
    int part = 31;
    for (int bit : {16, 4, 8, 1, 2}) if (run_from(b, F, part & ~bit, false)) part &= ~bit;
    int e = F; while (e > b && run_from(b, e - 1, part, false)) --e;
    std::printf("needed: %s%s%s%s%s, frames %d to %d\n", part & 1 ? "stick x " : "", part & 2 ? "stick y " : "", part & 4 ? "C-stick " : "", part & 8 ? "buttons " : "", part & 16 ? "trigger " : "", b - 123, e - 123);
    for (int i = b - 3; i <= F; ++i) { const Input &q = f[2 * i + K], &w = t[2 * i + K]; const Clue& c = g.clue(i, K); std::printf("%5d %3d %9.4f %9.4f found [%d,%d %d,%d %d %x] true [%d,%d %d,%d %d %x]\n", i - 123, c.action, c.x, c.y, q.x, q.y, q.cx, q.cy, q.trigger, q.buttons, w.x, w.y, w.cx, w.cy, w.trigger, w.buttons); }
    return;
  }
  std::printf("the true inputs don't fit from any of the last 79 frames\n"); run_from(F - 1, F, 31, true); run_from(F - 20, F, 31, true); run_from(F - 60, F, 31, true);
}
int main(int n, char** v) { if (const char* e = std::getenv("VSLP_NEAR")) g_near = (float)std::atof(e); g_n = n; g_v = v; g.load(v[3]); f = read_inputs(v[4]); t = read_inputs(v[5]); seeds = read_seeds(v[4]); F = std::atoi(v[6]) + 123; K = std::atoi(v[7]) - 1; f.resize(2 * g.frames()); f[2 * F] = f[2 * F - 2]; f[2 * F + 1] = f[2 * F - 1];  run(v[1], v[2], g.setup, body); }
