// Cosmetics > Audio: how loud a song is, the way broadcast measures it (ITU-R BS.1770: the K weighting, 400 ms blocks,
// the two gates), so an added song can be brought to the loudness of the game's own music ("Level to the game").
// Header only, pure. The filters are made for the sound's own rate (the standard prints them for 48 kHz only).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cosmetics_audio::loudness {

// The game's own music, measured from the disc's 98 songs on 2026-12-24 (tests/hps_file_test.cpp prints the table):
// the middle song's loudness (the quietest is -19.6, the loudest -8.9, eight in ten between -16.3 and -12.0). An added
// song with "Level to the game" on is brought to this.
inline constexpr double kGameLufs = -14.1;
inline constexpr double kSilence = -200.0;

namespace detail {
struct Biquad {
  double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
  double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
inline Biquad shelf(double rate) {      // the head's effect: +4 dB above about 1.7 kHz
  const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
  const double k = std::tan(3.141592653589793 * f0 / rate), vh = std::pow(10.0, gain / 20.0), vb = std::pow(vh, 0.4996667741545416);
  const double a0 = 1.0 + k / q + k * k;
  return {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
}
inline Biquad highpass(double rate) {   // below about 38 Hz is left out
  const double f0 = 38.13547087602444, q = 0.5003270373238773;
  const double k = std::tan(3.141592653589793 * f0 / rate), a0 = 1.0 + k / q + k * k;
  return {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
}
}  // namespace detail

// The integrated loudness in LUFS of two channels of 16-bit sound; kSilence when there is nothing to measure.
inline double measure(const std::vector<int16_t>& left, const std::vector<int16_t>& right, uint32_t rate) {
  const size_t n = std::min(left.size(), right.size());
  const size_t block = (size_t)(rate * 0.4), hop = block / 4;
  if (rate == 0 || n < block || hop == 0) return kSilence;
  detail::Biquad s[2] = {detail::shelf(rate), detail::shelf(rate)}, h[2] = {detail::highpass(rate), detail::highpass(rate)};
  // The weighted power of each hop; a block is four of them.
  std::vector<double> hops(n / hop, 0.0);
  for (size_t i = 0; i < hops.size() * hop; ++i) {
    const double l = h[0].run(s[0].run(left[i] / 32768.0)), r = h[1].run(s[1].run(right[i] / 32768.0));
    hops[i / hop] += l * l + r * r;
  }
  std::vector<double> blocks;
  for (size_t b = 0; b + 4 <= hops.size(); ++b) blocks.push_back((hops[b] + hops[b + 1] + hops[b + 2] + hops[b + 3]) / (double)(hop * 4));
  const auto lufs = [](double power) { return power > 0 ? -0.691 + 10.0 * std::log10(power) : kSilence; };
  double sum = 0; size_t count = 0;
  for (double p : blocks) if (lufs(p) > -70.0) { sum += p; ++count; }          // the absolute gate
  if (!count) return kSilence;
  const double relative = lufs(sum / count) - 10.0;                              // the relative gate
  sum = 0; count = 0;
  for (double p : blocks) if (lufs(p) > -70.0 && lufs(p) > relative) { sum += p; ++count; }
  return count ? lufs(sum / count) : kSilence;
}

// The factor that brings a sound of this loudness to the game's, held to a sensible range (-24 to +24 dB).
inline double gain_to_game(double lufs) {
  if (lufs <= kSilence + 1.0) return 1.0;
  return std::pow(10.0, std::clamp(kGameLufs - lufs, -24.0, 24.0) / 20.0);
}

}  // namespace cosmetics_audio::loudness
