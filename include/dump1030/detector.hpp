// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Streaming pulse detector and P6 DPSK demodulator.
#pragma once
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <vector>

#include "dump1030/uplink.hpp"

namespace d1030 {

using cf = std::complex<float>;

struct DetectorConfig {
  double fs = 10e6;
  double threshold_db = 8;      // pulse detection threshold above the median envelope
  int min_votes = 3;            // timing offsets that must agree on the same message
  bool report_undecoded = false;
};

struct Event {
  uint64_t sample = 0;          // P6 leading edge as detected (integer sample)
  double p6_start = 0;          // refined P6 leading edge (fractional sample), from the bit timing
  double width_us = 0;
  double snr_db = 0;
  int nbits = 0;
  bool decoded = false;
  std::vector<uint8_t> bits;
  Uplink msg;
  int votes = 0;
  double conf = 0;              // mean |cos| of the chip phase decisions, 0..1
  double cfo_hz = 0;
  double p1_db = std::numeric_limits<double>::quiet_NaN();  // P1/P2 level relative to P6
  double p2_db = std::numeric_limits<double>::quiet_NaN();
};

class Detector {
 public:
  explicit Detector(const DetectorConfig& c);
  // Feed samples; completed events are appended to `out` in time order.
  void push(const cf* z, size_t n, std::vector<Event>& out);
  // Process everything left at end of stream.
  void flush(std::vector<Event>& out);
  uint64_t samples() const { return base_ + buf_.size(); }
  double noise() const { return noise_; }
  uint64_t pulses_p6() const { return n_p6_; }
  uint64_t bad_samples() const { return n_bad_; }  // non-finite or absurd input samples zeroed

 private:
  void process_block(uint64_t b, bool final, std::vector<Event>& out);
  Event demod(uint64_t s, uint64_t e) const;

  DetectorConfig c_;
  double us_;                  // samples per microsecond
  size_t block_, head_, tail_; // block size, look-back and look-ahead (samples)
  int smooth_;
  std::vector<float> taps_;
  std::vector<cf> buf_;
  uint64_t base_ = 0;          // absolute index of buf_[0]
  uint64_t next_block_ = 0;
  double noise_ = 0;
  double last_emitted_ = -1e18;  // p6_start of the last event emitted (dedup across block overlaps)
  uint64_t n_p6_ = 0, n_bad_ = 0;
  double q10_ratio_ = 2.0;
};

}  // namespace d1030
