// The engine against the replay it was given: the true inputs must give the replay's own frames, straight through and with
// the match thrown back again and again. check.exe LIBRARY ISO GAME.clues GAME.truth [frames]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "match.h"
using namespace engine;
static Match g; static std::map<int, uint32_t> g_seeds; static std::vector<Input> g_true; static int g_frames;
static Pair truth(int i) { Pair p; p.p[0] = g_true[2 * i]; p.p[1] = g_true[2 * i + 1]; if (const auto s = g_seeds.find(i + g.setup.first); s != g_seeds.end()) p.seed = s->second; return p; }
static void body() {
  int n = std::min<int>(g_frames, g.last - g.setup.first + 1);
  std::printf("the first frame's seed is %08X\n", seed_now());
  std::vector<StateP> at;
  int bad = 0, firstbad = -999;
  // VSLP_DUMP: each frame's seed and both players' inputs as the game sees them, for make_slp.py.
  FILE* dump = std::getenv("VSLP_DUMP") ? std::fopen(std::getenv("VSLP_DUMP"), "wb") : nullptr;
  const auto put = [&](int i, uint32_t seed) { if (!dump) return; std::fwrite(&seed, 4, 1, dump); for (int k = 0; k < 2; ++k) { float o[5]; uint32_t b; process(g_true[2 * i + k], o, &b); std::fwrite(o, 4, 5, dump); std::fwrite(&b, 4, 1, dump); std::fwrite(&g_true[2 * i + k], 1, sizeof(Input), dump); } };
  put(0, g.setup.seed);
  FILE* results = std::getenv("VSLP_RESULTS") ? std::fopen(std::getenv("VSLP_RESULTS"), "wb") : nullptr;   // what every frame came to, for judge.py
  if (std::getenv("VSLP_TO")) n = std::min(n, std::atoi(std::getenv("VSLP_TO")) - g.setup.first + 1);   // only up to this frame
  double t0 = now();
  for (int i = 1; i < n; ++i) {
    if (i % 10 == 1) at.push_back(keep());
    { const Pair q = truth(i); put(i, q.seed ? q.seed : seed_now()); }
    const Result r = step(truth(i));
    if (results) std::fwrite(&r, sizeof r, 1, results);
    for (int k = 0; k < 2; ++k) if (!same(r.p[k], g.clue(i, k))) {
      if (!bad++) firstbad = i + g.setup.first;
      if (bad < 6) std::printf("frame %d P%d: action %d/%d x %.5f/%.5f y %.5f/%.5f\n", i + g.setup.first, k + 1, r.p[k].action, g.clue(i, k).action, r.p[k].x, g.clue(i, k).x, r.p[k].y, g.clue(i, k).y);
    }
  }
  std::printf("straight through: %d frames, %d differ (first %d), %.0f frames a second\n", n, bad, firstbad, n / (now() - t0));
  if (dump) std::fclose(dump);
  if (results) std::fclose(results);
  if (std::getenv("VSLP_ONCE")) return;
  // Jumps all over the match, each followed by up to ten frames.
  std::srand(1); bad = 0;
  times() = Times{};
  int played = 0; t0 = now();
  for (int j = 0; j < 4000; ++j) {
    const int a = std::rand() % (int)at.size();
    go_to(at[a]);
    for (int i = a * 10 + 1; i < std::min(n, a * 10 + 11); ++i) {
      const Result r = step(truth(i)); ++played;
      for (int k = 0; k < 2; ++k) bad += !same(r.p[k], g.clue(i, k));
    }
  }
  Times t = times();
  std::printf("far jumps: 4000 and %d frames, %d differ; %.3f ms a jump (%.0f pages), %.0f frames a second in all\n", played, bad, t.ret / t.returns * 1e3, (double)t.pages_put / t.returns, played / (now() - t0));
  // What the search does: the same frame again and again with something else, then the true one kept.
  times() = Times{}; bad = 0; t0 = now(); go_to(at[0]);
  const int m = std::min(n, 1500);
  for (int i = 1; i < m; ++i) {
    StateP s = keep();
    for (int c = 0; c < 8; ++c) { Pair q = truth(i); q.p[c & 1].buttons ^= 0x100 << (c >> 1); q.p[c & 1].x = (int8_t)(c * 20 - 70); step(q); go_to(s); }
    const Result r = step(truth(i));
    for (int k = 0; k < 2; ++k) bad += !same(r.p[k], g.clue(i, k));
  }
  t = times();
  std::printf("same frame tried 9 times: %d frames, %d differ; %.0f tries a second; a try %.1f us of which back %.1f us (%.0f pages); keeping %.1f us (%.0f pages)\n",
              m, bad, t.steps / (now() - t0), t.step / t.steps * 1e6, t.ret / t.returns * 1e6, (double)t.pages_put / t.returns, t.keep / t.keeps * 1e6, (double)t.pages_kept / t.keeps);
  std::printf("a state covers %.1f MB\n", covered() / 1048576.0);
}
static_assert(sizeof(Seen) == 32 && sizeof(Result) == 68);
int main(int c, char** v) {
  if (const char* e = std::getenv("VSLP_NEAR")) g_near = (float)std::atof(e);
  if (c < 5) return 2;
  g.load(v[3]); g_whole = g.blurred;   // blurred clues give whole percents, as a video does
  g_true = read_inputs(v[4]); g_seeds = read_seeds(v[4]); g_frames = c > 5 ? std::atoi(v[5]) : 1 << 30;
  run(v[1], v[2], g.setup, body);
}
