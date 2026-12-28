// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/vrr_pacer.h"

#include <algorithm>

namespace crt {

VrrPacer::VrrPacer(Clock& clock, const BudgetConfig& budget, const VrrConfig& cfg)
    : clock_(clock), budget_(budget), cfg_(cfg) {}

VrrSlot VrrPacer::begin_frame() {
  VrrSlot s;
  s.start_time = clock_.now();
  s.flip_deadline = s.start_time + budget_.budget_s();
  return s;
}

double VrrPacer::flip_lead_s() const {
  const double lead = (cfg_.learn_flip_lead ? learned_lead_s_ : 0.0) + cfg_.flip_lead_offset_s;
  return std::max(-0.002, std::min(lead, 0.004));
}

void VrrPacer::wait_until(double t) {
  for (;;) {
    const double now = clock_.now();
    if (now >= t) return;
    const double remaining = t - now;
    const double spin = std::max(cfg_.spin_s, oversleep_ + 0.0002);
    if (remaining > spin) {
      const double want = remaining - spin;
      const double before = clock_.now();
      clock_.sleep_for(want);
      const double over = clock_.now() - before - want;
      oversleep_ = std::max(over, oversleep_ * 0.99);   // the worst recent oversleep, slowly forgotten
    }
    else clock_.spin_pause();   // the last stretch: spin on the clock
  }
}

void VrrPacer::wait_to_flip(double t) {
  if (last_flip_ >= 0) t = std::max(t, last_flip_ + cfg_.min_step_s);
  wait_until(t - flip_lead_s());
  last_flip_ = std::max(t, clock_.now() + flip_lead_s());   // when this flip lands: its time, or later if late
}

bool VrrPacer::refresh_on_time(const VrrSlot& slot, int k, double step) const {
  const double t = refresh_time(slot, k, step);
  return last_flip_ < 0 || last_flip_ + cfg_.min_step_s <= t + cfg_.late_tolerance_s;
}

void VrrPacer::wait_for_flip(const VrrSlot& slot) { wait_to_flip(slot.flip_deadline); }

void VrrPacer::wait_for_refresh(const VrrSlot& slot, int k, double step) { wait_to_flip(refresh_time(slot, k, step)); }

void VrrPacer::end_frame(const VrrSlot& slot, const WorkSample& work, double flipped) {
  const double late = flipped - slot.flip_deadline;
  const bool missed = late > cfg_.late_tolerance_s;
  budget_.record(work, missed);
  ++stats_.frames;
  if (missed) {
    ++stats_.late;
    stats_.worst_late_s = std::max(stats_.worst_late_s, late);
  }
}

void VrrPacer::note_refresh(const VrrSlot& slot, int k, double step, double flipped) {
  if (flipped - refresh_time(slot, k, step) > cfg_.late_tolerance_s) ++stats_.late_refreshes;
}

void VrrPacer::note_present(double call_s) {
  if (!cfg_.learn_flip_lead) return;
  lead_samples_[lead_next_] = std::max(0.0, std::min(call_s, 0.004));
  lead_next_ = (lead_next_ + 1) % 63;
  if (lead_count_ < 63) ++lead_count_;
  double v[63];
  std::copy(lead_samples_, lead_samples_ + lead_count_, v);
  std::nth_element(v, v + lead_count_ / 2, v + lead_count_);
  learned_lead_s_ = v[lead_count_ / 2];   // the median: a stall now and then does not move every flip
}

}  // namespace crt
