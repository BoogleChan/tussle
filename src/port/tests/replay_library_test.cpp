// The replay library on real .slp files: prints each one's summary, statistics and first
// conversions. Not part of the CMake build. On Linux, from port/:
//   g++ -std=c++17 -Iruntime/hle -Ithird_party tests/replay_library_test.cpp runtime/hle/replay_library.cpp -o replay_library_test
//   ./replay_library_test replays/*.slp
#include "replay_library.h"
#include <cstdio>
int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    replay::Stats st; std::string why;
    if (!replay::compute_stats(argv[i], st, &why)) { std::printf("%s: %s\n", argv[i], why.c_str()); continue; }
    const auto& s = st.summary;
    std::printf("\n%s v%s stage %d %s last %d method %d lras %d winner %d start %s finished %d clips %zu\n", argv[i], s.version.c_str(), s.stage,
                replay::clock(s.last_frame - replay::kFirstFrame + 1).c_str(), s.last_frame, s.end_method, s.lras, s.winner, s.start_at.c_str(), s.finished, s.clips.size());
    for (auto& p : s.players) if (p.present) std::printf("  P%d char %d color %d type %d stocks %d->%d %.0f%% place %d '%s' '%s'\n", p.port+1, p.character, p.color, p.type, p.start_stocks, p.end_stocks, p.end_percent, p.placement, p.name.c_str(), p.code.c_str());
    for (auto& p : st.players)
      std::printf("  P%d kills %d deaths %d sd %d dmg %.1f open %d succ %d (%.1f%%) opk %.1f dpo %.1f neutral %d counter %d trades %d | roll %d ad %d sd %d wd %d wl %d dd %d ledge %d | ipm %.1f dpm %.1f lc %d/%d peak %.0f\n",
                  p.port+1, p.kills, p.deaths, p.self_destructs, p.damage_done, p.openings, p.successful, p.openings ? 100.0*p.successful/p.openings : 0, p.openings_per_kill(), p.damage_per_opening(),
                  p.neutral_wins, p.counter_hits, p.trades, p.rolls, p.air_dodges, p.spot_dodges, p.wavedashes, p.wavelands, p.dash_dances, p.ledge_grabs, p.inputs_per_minute, p.digital_per_minute,
                  p.l_cancels, p.l_cancels + p.l_cancel_misses, p.peak_percent);
    int shown = 0;
    for (auto& c : st.conversions) if (shown++ < 6) std::printf("    P%d on P%d %s-%s %.0f%%->%.0f%% moves %zu %s%s\n", c.attacker+1, c.defender+1, replay::clock(c.start - replay::kFirstFrame).c_str(), replay::clock(c.end - replay::kFirstFrame).c_str(), c.start_percent, c.end_percent, c.moves.size(),
      c.opening == replay::Conversion::NeutralWin ? "neutral" : c.opening == replay::Conversion::CounterHit ? "counter" : c.opening == replay::Conversion::Trade ? "trade" : "?", c.killed ? " KILL" : "");
  }
}
