// For working on the search: the true inputs up to a frame, then every stick x there: scan LIBRARY ISO CLUES TRUTH FRAME PLAYER
#include "match.h"
using namespace engine;
static Match g; static std::vector<Input> t; static int F, K, Y = 999, S = 0;   // Y: the stick's y; S: changed from so many frames before on
static void body() {
  StateP s;
  for (int i = 1; i <= F; ++i) {
    if (i == F - S) s = keep();
    if (i > F - 8) for (int k = 0; k < 2; ++k) { const Input& q = t[2 * i + k]; std::printf("%5d P%d %3d %.6f %.6f [%d,%d %d,%d %d %x]\n", i - 123, k + 1, g.clue(i, k).action, g.clue(i, k).x, g.clue(i, k).y, q.x, q.y, q.cx, q.cy, q.trigger, q.buttons); }
    Pair p{{t[2 * i], t[2 * i + 1]}}; step(p);
  }
  std::string was; const Clue& c = g.clue(F, K);
  for (int x = -128; x < 128; ++x) {   // runs of the same outcome
    Pair p{{t[2 * F], t[2 * F + 1]}}; p.p[K].x = (int8_t)x; if (Y != 999) p.p[K].y = (int8_t)Y;
    go_to(s); Result r;
    for (int j = F - S; j <= F; ++j) { Pair q{{t[2 * j], t[2 * j + 1]}}; q.p[K] = p.p[K]; r = step(q); }
    char w[100]; std::snprintf(w, sizeof w, "%d %.6f %.6f %+.0f", r.p[K].action, r.p[K].x, r.p[K].y, r.p[K].facing);
    if (w != was) std::printf("from %d: %s%s\n", x, w, same(r.p[K], c) ? "  <-- the clue" : ""); was = w;
  }
  std::printf("\n");
}
int main(int n, char** v) { g.load(v[3]); t = read_inputs(v[4]); t.resize(2 * g.frames());  F = std::atoi(v[5]) + 123; if (t[2 * F] == Input() && t[2 * F + 1] == Input()) { t[2 * F] = t[2 * F - 2]; t[2 * F + 1] = t[2 * F - 1]; } K = std::atoi(v[6]) - 1; if (n > 7) Y = std::atoi(v[7]); if (n > 8) S = std::atoi(v[8]); run(v[1], v[2], g.setup, body); }
