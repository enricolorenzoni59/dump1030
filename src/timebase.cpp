#include "dump1030/timebase.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace d1030 {

Timebase::Timebase(double fs, double window_s, double gap_us)
    : fs_(fs), fixed_(false), window_s_(window_s), gap_us_(gap_us) {}

Timebase::Timebase(double fs, int64_t start_ns) : fs_(fs), fixed_(true), have_(true), base_ns_(start_ns) {}

static int64_t samples_ns(double sample, double fs) { return int64_t(std::llround(sample / fs * 1e9)); }

void Timebase::observe(uint64_t sample_end, int64_t host_ns) {
  if (fixed_) return;
  const int64_t off = host_ns - samples_ns(double(sample_end), fs_);
  obs_.emplace_back(sample_end, off);
  const uint64_t win = uint64_t(window_s_ * fs_), conf = uint64_t(std::min(confirm_s_, window_s_ / 2) * fs_);
  while (!obs_.empty() && obs_.front().first + win < sample_end) obs_.pop_front();
  have_ = true;
  // gap: the minimum of the last confirm_s_ seconds sits above the minimum of the older observations
  int64_t recent_min = INT64_MAX, older_min = INT64_MAX;
  for (const auto& o : obs_) {
    if (o.first + conf < sample_end) older_min = std::min(older_min, o.second);
    else recent_min = std::min(recent_min, o.second);
  }
  if (older_min != INT64_MAX && recent_min - older_min > int64_t(gap_us_ * 1e3)) {
    gaps_.push_back({sample_end, double(recent_min - older_min) / 1e3});
    while (!obs_.empty() && obs_.front().first + conf < sample_end) obs_.pop_front();
  }
  int64_t m = INT64_MAX;
  for (const auto& o : obs_) m = std::min(m, o.second);
  base_ns_ = m;
}

int64_t Timebase::to_ns(double sample) const { return base_ns_ + samples_ns(sample, fs_); }

std::vector<Gap> Timebase::take_gaps() {
  std::vector<Gap> g;
  g.swap(gaps_);
  return g;
}

}  // namespace d1030
