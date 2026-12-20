// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/detector.hpp"
#include "dump1030/modulator.hpp"
#include "dump1030/uplink.hpp"
#include <cmath>
#include <functional>
#include <map>
#include <random>

using namespace d1030;

// The streaming detector must give identical results whatever the chunking.
TEST(chunking_does_not_change_results) {
  SynthConfig c; c.duration_us = 60 * 45.0 + 100; c.noise_rms = 40; c.seed = 3;
  std::vector<Burst> bs;
  std::mt19937 rng(11);
  for (int i = 0; i < 60; ++i) {
    UplinkSpec s;
    int k = i % 4;
    if (k == 0) { s.uf = 11; s.pr = 1; s.si = 35; }
    else if (k == 1) { s.uf = 4; s.address = rng() & 0xFFFFFF; s.di = 3; s.sis = 35; }
    else if (k == 2) { s.uf = 16; s.address = rng() & 0xFFFFFF; }
    else { s.uf = 0; s.address = rng() & 0xFFFFFF; s.rl = 1; }
    Burst b; b.t_us = 20.0 + 45.0 * i + double(rng() % 1000) / 1000.0; b.bits = build_uplink(s); b.amplitude = 800.0 + double(rng() % 800);
    bs.push_back(b);
  }
  auto z = synthesize(c, bs);
  auto run_chunks = [&](std::function<size_t()> next) {
    DetectorConfig dc; Detector d(dc); std::vector<Event> ev;
    size_t pos = 0;
    while (pos < z.size()) { size_t n = std::min(next(), z.size() - pos); d.push(z.data() + pos, n, ev); pos += n; }
    d.flush(ev);
    return ev;
  };
  auto ref = run_chunks([&] { return z.size(); });
  std::mt19937 r2(99);
  auto small = run_chunks([&] { return size_t(1 + r2() % 5000); });
  auto tiny = run_chunks([&] { return size_t(1 + r2() % 97); });
  int decoded = 0;
  for (auto& e : ref) decoded += e.decoded;
  CHECK_EQ(decoded, 60);
  for (auto* other : {&small, &tiny}) {
    CHECK_EQ(other->size(), ref.size());
    for (size_t i = 0; i < std::min(other->size(), ref.size()); ++i) {
      CHECK_EQ((*other)[i].sample, ref[i].sample);
      CHECK(bits_equal((*other)[i].bits, ref[i].bits));
    }
  }
}

namespace {
std::vector<Event> run_chunked(const std::vector<cf>& z, std::function<size_t()> next, DetectorConfig dc = {}) {
  Detector d(dc); std::vector<Event> ev;
  size_t pos = 0;
  while (pos < z.size()) { size_t n = std::min(next(), z.size() - pos); d.push(z.data() + pos, n, ev); pos += n; }
  d.flush(ev);
  return ev;
}
constexpr double kBlockUs = 65536 / 10.0;  // internal block length at 10 Msps
}  // namespace

// Interrogations whose preamble or P6 straddle an internal block boundary must be found exactly once.
TEST(block_boundary_straddling_bursts_are_found_once) {
  SynthConfig c; c.noise_rms = 30; c.seed = 21;
  std::vector<Burst> bs;
  const double offs[] = {-40.0, -20.0, -3.6, -3.5, -3.4, -1.0, -0.05, 0.0, 0.05, 1.0, 8.0, 30.0};
  int k = 1;
  for (double o : offs) {
    UplinkSpec s; s.uf = 4; s.address = 0x400000u + uint32_t(k); s.di = 3; s.sis = 35;
    Burst b; b.t_us = k * kBlockUs + o - 3.5; b.bits = build_uplink(s); b.amplitude = 1000;  // P6 edge at boundary + o
    bs.push_back(b);
    ++k;
  }
  c.duration_us = (k + 0.5) * kBlockUs;
  auto z = synthesize(c, bs);
  std::mt19937 r(5);
  for (auto next : std::vector<std::function<size_t()>>{[&] { return z.size(); }, [&] { return size_t(1 + r() % 7000); }}) {
    auto ev = run_chunked(z, next);
    std::map<uint32_t, int> seen;
    for (auto& e : ev) if (e.decoded) ++seen[e.msg.address];
    int ok = 0;
    for (int i = 1; i < k; ++i) ok += seen[0x400000u + uint32_t(i)] == 1;
    CHECK_EQ(ok, k - 1);
    CHECK_EQ(ev.size(), size_t(k - 1));
  }
}

// Many blocks, many bursts: chunking must not change anything, and nothing may be lost.
TEST(long_stream_across_many_blocks_is_chunk_invariant) {
  SynthConfig c; c.noise_rms = 40; c.seed = 8;
  std::vector<Burst> bs;
  std::mt19937 rng(17);
  for (int i = 0; i < 300; ++i) {
    UplinkSpec s; s.uf = (i % 3 == 0) ? 11 : 5;
    if (s.uf == 11) { s.pr = 1; s.si = 35; } else { s.address = rng() & 0xFFFFFF; s.di = 3; s.sis = 35; }
    Burst b; b.t_us = 30.0 + 700.0 * i + double(rng() % 1000) / 1000.0; b.bits = build_uplink(s);
    b.amplitude = 700.0 + double(rng() % 900);
    bs.push_back(b);
  }
  c.duration_us = 300 * 700.0 + 100;
  auto z = synthesize(c, bs);
  std::mt19937 r2(3);
  auto ref = run_chunked(z, [&] { return z.size(); });
  auto small = run_chunked(z, [&] { return size_t(1 + r2() % 20000); });
  int decoded = 0;
  for (auto& e : ref) decoded += e.decoded;
  CHECK_EQ(decoded, 300);
  CHECK_EQ(small.size(), ref.size());
  for (size_t i = 0; i < std::min(small.size(), ref.size()); ++i) {
    CHECK_EQ(small[i].sample, ref[i].sample);
    CHECK(bits_equal(small[i].bits, ref[i].bits));
  }
}

// A burst in a final block that holds little more than the burst itself (noise median would be signal).
TEST(burst_in_short_final_block_is_decoded) {
  SynthConfig c; c.noise_rms = 20; c.seed = 2; c.duration_us = 6575;
  UplinkSpec s; s.uf = 11; s.pr = 1; s.si = 35;
  Burst b; b.t_us = 6555; b.bits = build_uplink(s); b.amplitude = 1000;
  auto ev = run_chunked(synthesize(c, {b}), [] { return size_t(4096); });
  CHECK_EQ(ev.size(), size_t(1));
  if (!ev.empty()) CHECK(ev[0].decoded);
}

// `sample` is the refined P6 edge rounded, so it agrees with t_us.
TEST(sample_matches_refined_p6_edge) {
  SynthConfig c; c.noise_rms = 20; c.seed = 4; c.duration_us = 200;
  UplinkSpec s; s.uf = 11; s.pr = 1; s.si = 35;
  for (double frac : {0.0, 0.3, 0.7}) {
    Burst b; b.t_us = 50 + frac / 10; b.bits = build_uplink(s); b.amplitude = 1000;
    auto ev = run_chunked(synthesize(c, {b}), [] { return size_t(1 << 20); });
    CHECK_EQ(ev.size(), size_t(1));
    if (!ev.empty()) CHECK(std::fabs(double(ev[0].sample) - ev[0].p6_start) <= 0.5);
  }
}

// The default threshold must catch interrogations ~14 dB above the noise (seen on air: the
// median Poggio Renatico message was 16.5 dB, and a 12 dB threshold lost a third of them).
TEST(default_threshold_finds_weak_interrogations) {
  int found = 0;
  for (int seed = 1; seed <= 20; ++seed) {
    SynthConfig c; c.noise_rms = 100; c.seed = uint32_t(seed); c.duration_us = 200;
    UplinkSpec s; s.uf = 5; s.address = 0x4BB852; s.di = 3; s.sis = 35;
    Burst b; b.t_us = 50 + 0.01 * seed; b.bits = build_uplink(s); b.amplitude = 500;  // ~14 dB envelope SNR
    auto ev = run_chunked(synthesize(c, {b}), [] { return size_t(1 << 20); });
    for (auto& e : ev) found += e.decoded && e.msg.address == 0x4BB852;
  }
  CHECK(found >= 19);
}
