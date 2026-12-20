// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/timebase.hpp"
#include <random>

using namespace d1030;

// Host timestamps arrive late by a random USB/scheduling delay; the timebase
// must recover the sample clock to well under a millisecond and detect lost samples.
TEST(timebase_recovers_time_and_detects_gap) {
  const double fs = 10e6;
  const int64_t t0_ns = 1797789000000000000LL;
  Timebase tb(fs, 10.0, 1000.0);
  std::mt19937 rng(4);
  std::exponential_distribution<double> late(1.0 / 6.0e6);  // mean 6 ms late (ns)
  const uint64_t block = 1 << 18;
  const int64_t lost_ns = 2000000;  // 2 ms of samples dropped at t = 20 s
  double worst_before = 0, worst_after = 0;
  int gaps = 0; double gap_lost = 0; uint64_t gap_sample = 0;
  for (uint64_t k = 1; k < 1500; ++k) {
    uint64_t sample_end = k * block;
    double secs = double(sample_end) / fs;
    int64_t true_ns = t0_ns + int64_t(std::llround(secs * 1e9));
    bool after = secs > 20.0;
    if (after) true_ns += lost_ns;  // the counter lags real time after the drop
    tb.observe(sample_end, true_ns + int64_t(late(rng)));
    for (auto& g : tb.take_gaps()) { ++gaps; gap_lost = g.lost_us; gap_sample = g.sample; }
    if (k > 100) {
      double err_us = std::fabs(double(tb.to_ns(double(sample_end)) - true_ns)) / 1e3;
      if (!after) worst_before = std::max(worst_before, err_us);
      else if (secs > 24.0) worst_after = std::max(worst_after, err_us);
    }
  }
  std::fprintf(stderr, "  worst error before %.0f us, after %.0f us\n", worst_before, worst_after);
  CHECK(worst_before < 300);
  CHECK(worst_after < 300);
  CHECK_EQ(gaps, 1);
  CHECK_NEAR(gap_lost, 2000.0, 300);
  // the gap is placed where the samples were lost, not where it was confirmed (3 s later); the
  // location is only as good as the run of late reads before the loss
  CHECK_NEAR(double(gap_sample) / fs, 20.0, 0.25);
  // and times on both sides of it stay right when asked for afterwards
  for (double secs : {12.0, 19.7, 20.3, 21.0, 30.0}) {
    int64_t true_ns = t0_ns + int64_t(std::llround(secs * 1e9)) + (secs > 20.0 ? lost_ns : 0);
    double err_us = std::fabs(double(tb.to_ns(secs * fs) - true_ns)) / 1e3;
    if (err_us >= 300) std::fprintf(stderr, "  t=%.1f s err %.0f us\n", secs, err_us);
    CHECK(err_us < 300);
  }
}

TEST(timebase_fixed_mode_is_exact) {
  Timebase tb(10e6, int64_t(1700000000) * 1000000000LL);
  CHECK_EQ(tb.to_ns(10'000'000.0), int64_t(1700000001) * 1000000000LL);
  CHECK_EQ(tb.to_ns(5.0), int64_t(1700000000) * 1000000000LL + 500);
}
