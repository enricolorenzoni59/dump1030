// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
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
  const int64_t gap_ns = int64_t(gap_us_ * 1e3);
  // The recent window must be homogeneous: late reads from before the loss at its start would
  // put its minimum between the old and the new floor and split one loss into several.
  int64_t newest_min = INT64_MAX;
  for (const auto& o : obs_)
    if (o.first + conf / 2 >= sample_end) newest_min = std::min(newest_min, o.second);
  const bool settled = newest_min != INT64_MAX && recent_min > newest_min - std::max<int64_t>(200000, gap_ns / 5);
  if (older_min != INT64_MAX && recent_min - older_min > gap_ns && settled) {
    // Locate the jump: the earliest observation from which every later offset stays above
    // the old floor by more than gap_ns. The samples were lost just before that read.
    std::vector<int64_t> suffix_min(obs_.size());
    int64_t m = INT64_MAX;
    for (size_t i = obs_.size(); i-- > 0;) suffix_min[i] = m = std::min(m, obs_[i].second);
    // An observation below the new floor (minus a little) must predate the loss; one above it is
    // ambiguous (a late read before the loss looks the same), so the location is uncertain by
    // the run of late reads just before the loss (tens of ms with typical USB jitter).
    const int64_t new_floor = recent_min, tol = std::min<int64_t>(200000, (recent_min - older_min) / 4);
    size_t j = obs_.size() - 1;
    while (j > 0 && suffix_min[j - 1] > new_floor - tol) --j;
    int64_t before = INT64_MAX;
    for (size_t i = 0; i < j; ++i) before = std::min(before, obs_[i].second);
    if (before == INT64_MAX) before = older_min;
    const uint64_t at = j > 0 ? obs_[j - 1].first : obs_[0].first;
    gaps_.push_back({at, double(suffix_min[j] - before) / 1e3});
    // close the current stretch with the floor it had before the gap
    if (segments_.empty()) segments_.emplace_back(0, before);
    else segments_.back().second = before;
    segments_.emplace_back(at, suffix_min[j]);
    obs_.erase(obs_.begin(), obs_.begin() + long(j));
  }
  int64_t m = INT64_MAX;
  for (const auto& o : obs_) m = std::min(m, o.second);
  base_ns_ = m;
  if (!segments_.empty()) segments_.back().second = m;
}

int64_t Timebase::to_ns(double sample) const {
  int64_t base = base_ns_;
  for (size_t i = segments_.size(); i-- > 0;)
    if (double(segments_[i].first) <= sample) { base = segments_[i].second; break; }
  return base + samples_ns(sample, fs_);
}

void Timebase::forget_before(uint64_t sample) {
  size_t drop = 0;
  while (drop + 1 < segments_.size() && segments_[drop + 1].first <= sample) ++drop;
  segments_.erase(segments_.begin(), segments_.begin() + long(drop));
}

std::vector<Gap> Timebase::take_gaps() {
  std::vector<Gap> g;
  g.swap(gaps_);
  return g;
}

}  // namespace d1030
