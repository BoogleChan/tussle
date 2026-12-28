// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/frame_budget.h"

#include <algorithm>
#include <cmath>

namespace crt {

FrameBudget::FrameBudget(const BudgetConfig& cfg) : cfg_(cfg) {
  if (cfg_.window < 8) cfg_.window = 8;
  if (cfg_.reserve_sim_frames < 1) cfg_.reserve_sim_frames = 1;
  sim_per_frame_.assign(cfg_.window, 0.0);
  other_.assign(cfg_.window, 0.0);
  budget_ = clamp(cfg_.initial_s);
  for (long& t : miss_times_) t = -1;
}

double FrameBudget::clamp(double v) const { return std::min(cfg_.max_s, std::max(cfg_.min_s, v)); }

double FrameBudget::quantile_of(std::vector<double> v, double q) {
  if (v.empty()) return 0;
  const size_t k = std::min(v.size() - 1, static_cast<size_t>(std::ceil(q * (v.size() - 1))));
  std::nth_element(v.begin(), v.begin() + k, v.end());
  return v[k];
}

void FrameBudget::set_quantile(double q) { cfg_.quantile = std::min(1.0, std::max(0.5, q)); }

void FrameBudget::set_reserve_sim_frames(int frames) {
  cfg_.reserve_sim_frames = std::max(1, frames);
  // Going online must not wait for the slow shrink path in reverse: recompute now.
  if (count_ > 0) {
    target_ = clamp((other_q_ + sim_q_ * cfg_.reserve_sim_frames) * (1.0 + cfg_.headroom) + cfg_.safety_s);
    if (target_ > budget_) budget_ = target_;
  }
}

void FrameBudget::record(const WorkSample& s, bool missed) {
  // A stall no plan within max_s could cover (the OS, a page fault, a hitch on the GPU) is
  // counted, but it neither enters the statistics nor raises the plan: raising it would only
  // add latency to every frame without saving that one. If such stalls become common, the
  // machine is simply too slow for the target: plan the maximum.
  const double observed = std::max(0.0, s.sim_s) + std::max(0.0, s.other_s);
  const bool fits = observed * (1.0 + cfg_.headroom) + cfg_.safety_s <= cfg_.max_s;
  unfit_rate_ = unfit_rate_ * 0.99 + (fits ? 0.0 : 0.01);
  if (!fits) {
    if (missed) ++misses_;
    ++outliers_;
    if (unfit_rate_ > 0.05) budget_ = cfg_.max_s;
    return;
  }

  const int frames = std::max(1, s.frames_simulated);
  sim_per_frame_[next_] = std::max(0.0, s.sim_s) / frames;
  other_[next_] = std::max(0.0, s.other_s);
  next_ = (next_ + 1) % cfg_.window;
  if (count_ < cfg_.window) ++count_;

  std::vector<double> sim(sim_per_frame_.begin(), sim_per_frame_.begin() + count_);
  std::vector<double> oth(other_.begin(), other_.begin() + count_);
  sim_q_ = quantile_of(std::move(sim), cfg_.quantile);
  other_q_ = quantile_of(std::move(oth), cfg_.quantile);
  target_ = clamp((other_q_ + sim_q_ * cfg_.reserve_sim_frames) * (1.0 + cfg_.headroom) + cfg_.safety_s);

  if (missed) {
    ++misses_;
    // A lone spike (the driver, the OS) only tears that frame: raising the plan for it would cost
    // every following frame latency and not save the next spike. Misses that repeat mean the work
    // itself got slower: then cover it at once and hold.
    miss_times_[miss_next_] = frame_;
    miss_next_ = (miss_next_ + 1) % kMissHistory;
    const long oldest = miss_times_[miss_next_];
    if (oldest >= 0 && frame_ - oldest < cfg_.repeat_window) {
      budget_ = clamp(std::max({budget_, target_, observed * (1.0 + cfg_.headroom) + cfg_.safety_s}));
      hold_ = cfg_.hold_after_miss;
      ++frame_;
      return;
    }
  }
  ++frame_;
  if (target_ >= budget_) {
    budget_ = target_;
  } else if (hold_ > 0) {
    --hold_;
  } else {
    budget_ = std::max(target_, budget_ - cfg_.shrink_per_frame_s);
  }
}

}  // namespace crt
