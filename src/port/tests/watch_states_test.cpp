// g++ -std=c++17 -static -Iruntime/hle tests/watch_states_test.cpp -o t && ./t
#include <cstdio>
#include <map>
#include <random>
#include "watch_states.h"
int main() {
  std::vector<uint8_t> a(3 * 1024 * 1024 + 777), b(5000);
  std::mt19937 r(1);
  const auto change = [&] { for (int i = 0; i < 300; ++i) a[r() % a.size()] = (uint8_t)r(); for (int i = 0; i < 5; ++i) b[r() % b.size()] = (uint8_t)r(); };
  watch_states::States s;
  s.begin({{a.data(), (uint32_t)a.size()}, {b.data(), (uint32_t)b.size()}});
  std::map<int32_t, std::pair<std::vector<uint8_t>, std::vector<uint8_t>>> was;
  int bad = 0;
  const auto check = [&](bool ok, const char* what) { if (!ok) { ++bad; std::printf("FAIL %s\n", what); } };
  for (int32_t f = -120; f < 600 * 70; ++f) if (s.due(f)) { change(); s.keep(f); was[f] = {a, b}; }
  check(s.kept() <= watch_states::States::kMost, "not too many");
  check(s.every() == 1200, "half as often once full");
  for (int k = 0; k < 40; ++k) {
    int32_t f = 0;
    check(s.at_or_before((int32_t)(r() % 42000), &f), "one before any frame");
    change();
    check(s.restore(f) && a == was[f].first && b == was[f].second, "restored whole");
  }
  int32_t f = 0;
  check(!s.at_or_before(-121, &f), "none before the first");
  check(!s.restore(5), "none kept there");
  if (!bad) std::printf("watch states: all good (%zu kept, %zu KB)\n", s.kept(), s.bytes() / 1024);
  return bad;
}
