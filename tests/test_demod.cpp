// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/detector.hpp"
#include "dump1030/modulator.hpp"
#include "dump1030/uplink.hpp"
#include <random>

using namespace d1030;

namespace {
std::vector<Event> run(const std::vector<cf>& z, double fs, int min_votes = 3) {
  DetectorConfig dc; dc.fs = fs; dc.min_votes = min_votes;
  Detector d(dc);
  std::vector<Event> ev;
  d.push(z.data(), z.size(), ev);
  d.flush(ev);
  return ev;
}
Burst burst(double t_us, const UplinkSpec& s, double amp = 1000) {
  Burst b; b.t_us = t_us; b.bits = build_uplink(s); b.amplitude = amp; return b;
}
UplinkSpec allcall_si35() { UplinkSpec s; s.uf = 11; s.pr = 1; s.si = 35; return s; }
}  // namespace

TEST(decodes_single_allcall_and_times_it) {
  SynthConfig c; c.fs = 10e6; c.duration_us = 200; c.noise_rms = 30;
  auto z = synthesize(c, {burst(50.0, allcall_si35())});
  auto ev = run(z, c.fs);
  CHECK_EQ(ev.size(), size_t(1));
  if (ev.size() != 1) return;
  CHECK(ev[0].decoded);
  CHECK_EQ(ev[0].msg.uf, 11);
  CHECK_EQ(ev[0].msg.si, 35);
  CHECK(ev[0].votes >= 3);
  CHECK(ev[0].snr_db > 25);
  // P6 leading edge is 3.5 us after P1
  CHECK_NEAR(ev[0].p6_start / c.fs * 1e6, 53.5, 0.05);
}

TEST(decodes_across_rates_offsets_and_cfo) {
  int bad = 0, total = 0;
  for (double fs : {8e6, 10e6, 20e6})
    for (double frac : {0.0, 0.13, 0.37, 0.5, 0.81})
      for (double cfo : {-40e3, 0.0, 25e3}) {
        SynthConfig c; c.fs = fs; c.duration_us = 120; c.noise_rms = 20; c.cfo_hz = cfo;
        c.seed = static_cast<uint32_t>(total + 7);
        UplinkSpec s; s.uf = 4; s.address = 0x4D2258; s.di = 3; s.sis = 35;
        double t0 = 30.0 + frac / fs * 1e6;
        auto ev = run(synthesize(c, {burst(t0, s)}), fs);
        ++total;
        bool ok = ev.size() == 1 && ev[0].decoded && ev[0].msg.address == 0x4D2258u && ev[0].msg.si == 35 &&
                  std::fabs(ev[0].p6_start / fs * 1e6 - (t0 + 3.5)) < 0.06 && std::fabs(ev[0].cfo_hz - cfo) < 3000;
        if (!ok) {
          ++bad;
          std::fprintf(stderr, "  fs=%g frac=%g cfo=%g: n=%zu", fs, frac, cfo, ev.size());
          if (!ev.empty()) std::fprintf(stderr, " dec=%d t=%.3f cfo=%.0f", ev[0].decoded, ev[0].p6_start / fs * 1e6, ev[0].cfo_hz);
          std::fprintf(stderr, "\n");
        }
      }
  CHECK_EQ(bad, 0);
}

TEST(decodes_long_112_bit_interrogation) {
  SynthConfig c; c.duration_us = 150; c.noise_rms = 20;
  UplinkSpec s; s.uf = 20; s.address = 0x710102; s.di = 1; s.iis = 2; s.ma = {0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x1};
  auto ev = run(synthesize(c, {burst(40, s)}), c.fs);
  CHECK_EQ(ev.size(), size_t(1));
  if (ev.empty()) return;
  CHECK_EQ(ev[0].msg.uf, 20);
  CHECK_EQ(ev[0].nbits, 112);
  CHECK_EQ(ev[0].msg.address, 0x710102u);
  CHECK_NEAR(ev[0].width_us, 30.25, 0.4);
}

TEST(measures_p1_p2_relative_to_p6) {
  SynthConfig c; c.duration_us = 120; c.noise_rms = 10;
  auto ev = run(synthesize(c, {burst(40, allcall_si35())}), c.fs);
  CHECK_EQ(ev.size(), size_t(1));
  if (ev.empty()) return;
  CHECK(!std::isnan(ev[0].p1_db));
  CHECK_NEAR(ev[0].p1_db, 0.0, 1.0);
  CHECK_NEAR(ev[0].p2_db, 0.0, 1.0);
}

TEST(no_p1_p2_reported_when_absent) {
  SynthConfig c; c.duration_us = 120; c.noise_rms = 10;
  Burst b = burst(40, allcall_si35()); b.preamble = false;
  auto ev = run(synthesize(c, {b}), c.fs);
  CHECK_EQ(ev.size(), size_t(1));
  if (!ev.empty()) CHECK(std::isnan(ev[0].p1_db));
}

TEST(decode_rate_at_moderate_snr) {
  // amplitude/noise_rms = 10 -> ~20 dB in the reported (median-envelope) SNR
  SynthConfig c; c.duration_us = 200 * 60.0 + 50; c.noise_rms = 100; c.seed = 42;
  std::vector<Burst> bs;
  std::mt19937 rng(5);
  for (int i = 0; i < 200; ++i) {
    UplinkSpec s; s.uf = 5; s.address = rng() & 0xFFFFFF; s.di = 0; s.iis = 3;
    bs.push_back(burst(20.0 + 60.0 * i, s, 1000));
  }
  auto ev = run(synthesize(c, bs), c.fs);
  int good = 0;
  for (auto& e : ev) if (e.decoded) ++good;
  std::fprintf(stderr, "  decoded %d/200\n", good);
  CHECK(good >= 195);
}

TEST(pure_noise_gives_no_decodes) {
  SynthConfig c; c.duration_us = 300000; c.noise_rms = 50; c.seed = 9;
  auto ev = run(synthesize(c, {}), c.fs);
  int dec = 0;
  for (auto& e : ev) if (e.decoded) ++dec;
  CHECK_EQ(dec, 0);
}

// Formats starting with "10" (UF20/21) can fake an SPR two chips late; the decoder must not slip.
TEST(no_two_chip_slip_on_uf20_and_uf21) {
  int bad = 0;
  for (int uf : {20, 21})
    for (int seed = 1; seed <= 20; ++seed) {
      SynthConfig c; c.duration_us = 120; c.noise_rms = 20; c.seed = uint32_t(seed);
      UplinkSpec s; s.uf = uf; s.address = 0x710102u + uint32_t(seed); s.di = 1; s.iis = 2;
      s.ma = {uint8_t(seed), 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
      auto ev = run(synthesize(c, {burst(30.0 + 0.037 * seed, s)}), c.fs);
      if (ev.size() != 1 || ev[0].msg.uf != uf || ev[0].msg.address != s.address) ++bad;
    }
  CHECK_EQ(bad, 0);
}

// P2 ends 0.7 us before P6; even when the envelope merges them, timing and width must come from P6.
TEST(p2_right_before_p6_does_not_break_decoding) {
  int bad = 0;
  for (int seed = 1; seed <= 60; ++seed)
    for (double frac : {0.0, 0.25, 0.5, 0.75}) {
      SynthConfig c; c.duration_us = 120; c.noise_rms = 20; c.seed = uint32_t(seed);
      UplinkSpec s; s.uf = 4; s.address = 0x4D2258; s.di = 3; s.sis = 35;
      auto ev = run(synthesize(c, {burst(30.0 + frac / c.fs * 1e6, s)}), c.fs);
      if (ev.size() != 1 || !ev[0].decoded || ev[0].width_us > 17.0) ++bad;
    }
  CHECK_EQ(bad, 0);
}

// A UF4 starts 00100: a four-chip-late timing slip can fake the SPR pattern; the end-of-pulse
// energy check must reject it.
TEST(no_four_chip_slip_on_uf4) {
  int bad = 0;
  for (int seed = 1; seed <= 40; ++seed) {
    SynthConfig c; c.duration_us = 120; c.noise_rms = 40; c.seed = uint32_t(seed + 100);
    UplinkSpec s; s.uf = 4; s.address = 0x400000u + uint32_t(seed * 977); s.di = 7; s.iis = 1;
    auto ev = run(synthesize(c, {burst(30.0 + 0.011 * seed, s)}), c.fs);
    if (ev.size() != 1 || ev[0].msg.uf != 4 || ev[0].msg.address != s.address) ++bad;
  }
  CHECK_EQ(bad, 0);
}
