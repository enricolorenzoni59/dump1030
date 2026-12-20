// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Maps the sample counter to UTC nanoseconds.
//
// Host mode: each read of samples is stamped with the host clock when it arrives,
// which is late by a variable USB/scheduling delay. The offset host - samples/fs
// therefore has a sharp lower edge (the true offset) plus positive jitter; we track
// the minimum over a sliding window. Lost samples make the counter fall behind real
// time: the offset jumps up and stays up; such jumps are reported as gaps.
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace d1030 {

struct Gap {
  uint64_t sample;  // first sample after the gap
  double lost_us;   // estimated duration of the missing samples
};

class Timebase {
 public:
  Timebase(double fs, double window_s, double gap_us);   // host mode
  Timebase(double fs, int64_t start_ns);                 // fixed: t = start + sample/fs
  void observe(uint64_t sample_end, int64_t host_ns);
  // Time of a sample. Each stretch between gaps keeps its own offset, so samples before a
  // gap stay right after it is found. Ask once the sample is at least confirm_s() old.
  int64_t to_ns(double sample) const;
  double confirm_s() const { return fixed_ ? 0.0 : confirm_s_; }
  // Drop the offsets of stretches that ended before `sample` (nothing older will be asked).
  void forget_before(uint64_t sample);
  size_t stretches() const { return segments_.empty() ? 1 : segments_.size(); }
  std::vector<Gap> take_gaps();
  int64_t offset_ns() const { return base_ns_; }
  bool fixed() const { return fixed_; }

 private:
  double fs_;
  bool fixed_;
  double window_s_ = 10, gap_us_ = 1000, confirm_s_ = 3;
  bool have_ = false;
  int64_t base_ns_ = 0;
  std::deque<std::pair<uint64_t, int64_t>> obs_;  // (sample_end, offset ns)
  std::vector<Gap> gaps_;
  std::vector<std::pair<uint64_t, int64_t>> segments_;  // closed stretches: (first sample, offset ns)
};

}  // namespace d1030
