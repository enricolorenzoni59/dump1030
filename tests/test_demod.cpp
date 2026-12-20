// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/detector.hpp"
#include "dump1030/modulator.hpp"
#include "dump1030/uplink.hpp"
#include <limits>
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
  SynthConfig c; c.duration_us = 150; c.noise_rms = 120;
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

// A noiseless signal (synthetic, or a very clean loopback) has a zero median envelope: the
// threshold must not collapse to zero and merge everything into one pulse.
TEST(noiseless_signal_decodes) {
  SynthConfig c; c.duration_us = 400; c.noise_rms = 0;
  auto ev = run(synthesize(c, {burst(50, allcall_si35(), 8000), burst(200, allcall_si35(), 8000)}), c.fs);
  CHECK_EQ(ev.size(), size_t(2));
  for (auto& e : ev) CHECK(e.decoded);
}

// Seen on an AntSDR E200 TX->RX loopback: every P6 was followed by ~8 us of carrier at -13 dB,
// so the pulse looked 25-50 us long and was dropped. In the air the same happens when another
// signal (DME, a second interrogation) follows the P6. With P1/P2 in place, decode it anyway.
TEST(p6_followed_by_other_signal_still_decodes) {
  int ok = 0, total = 0;
  for (int uf : {11, 4, 20}) {
    for (double tail_us : {8.0, 14.0, 20.0, 35.0}) {  // 14: a 56-bit P6 + tail looks like a 112-bit one
      SynthConfig c; c.duration_us = 200; c.noise_rms = 15; c.seed = uint32_t(uf * 100 + int(tail_us));
      UplinkSpec s; s.uf = uf;
      if (uf == 11) { s.pr = 1; s.si = 35; } else { s.address = 0x4D2258; s.di = 3; s.sis = 35; }
      auto bits = build_uplink(s);
      auto z = synthesize(c, {burst(40, s, 2000)});
      const double p6_end_us = 40 + 3.5 + 0.25 * double(bits.size()) + 2.25;
      for (long i = long(p6_end_us * 10); i < long((p6_end_us + tail_us) * 10) && i < long(z.size()); ++i)
        z[size_t(i)] += cf(300.0f, 150.0f);  // ~ -15 dB carrier right after the P6
      auto ev = run(z, c.fs);
      ++total;
      if (ev.size() == 1 && ev[0].decoded && bits_equal(ev[0].bits, bits) && std::fabs(ev[0].p6_start / 10 - 43.5) < 0.1) ++ok;
    }
  }
  CHECK_EQ(ok, total);
}

// ...but a long pulse with no P6 in it (a carrier with phase jumps, no preamble) is never
// forced into a decode, at any level.
TEST(long_pulse_without_preamble_is_not_forced) {
  int decodes = 0;
  for (int seed = 1; seed <= 50; ++seed) {
    SynthConfig c; c.duration_us = 200; c.noise_rms = 15; c.seed = uint32_t(seed);
    auto z = synthesize(c, {});
    std::mt19937 rng{uint32_t(seed)};
    float ph = 0;
    for (long i = 400; i < 400 + 200 + seed * 13; ++i) {
      if (i % 3 == 0 && rng() % 2) ph += 3.14159f;  // random 180-degree reversals every 0.3 us
      z[size_t(i)] += std::polar(1500.0f, ph);
    }
    for (auto& e : run(z, c.fs)) decodes += e.decoded;
  }
  CHECK_EQ(decodes, 0);
}

TEST(short_p6_with_tail_never_decodes_as_long) {
  int wrong = 0, right = 0;
  for (int seed = 1; seed <= 300; ++seed) {
    SynthConfig c; c.duration_us = 150; c.noise_rms = 120; c.seed = uint32_t(seed);
    UplinkSpec s; s.uf = 0; s.address = 0x471F66; s.rl = 1; s.aq = 1;
    auto bits = build_uplink(s);
    auto z = synthesize(c, {burst(40, s, 1000)});
    for (long i = 597; i < 597 + 80 + seed % 120; ++i) z[size_t(i)] += cf(180.0f, 90.0f);
    for (auto& e : run(z, c.fs)) {
      if (e.decoded && bits_equal(e.bits, bits)) ++right;
      else if (e.decoded) ++wrong;
    }
  }
  std::fprintf(stderr, "  right %d wrong %d of 300\n", right, wrong);
  CHECK_EQ(wrong, 0);
  CHECK(right >= 290);
}

// The noise estimate of a capture too short for a median must match that of a long one.
TEST(short_capture_noise_estimate_matches_long) {
  int short_ok = 0, long_ok = 0;
  for (int seed = 1; seed <= 20; ++seed) {
    for (double dur : {100.0, 6500.0}) {
      SynthConfig c; c.duration_us = dur; c.noise_rms = 100; c.seed = uint32_t(seed);
      auto ev = run(synthesize(c, {burst(50, allcall_si35(), 400)}), c.fs);
      const bool ok = ev.size() == 1 && ev[0].decoded;
      (dur < 1000 ? short_ok : long_ok) += ok;
    }
  }
  std::fprintf(stderr, "  short %d long %d of 20\n", short_ok, long_ok);
  CHECK(short_ok >= long_ok - 2);
}

// A noiseless signal must decode at every allowed threshold.
TEST(noiseless_signal_decodes_at_any_threshold) {
  for (double t : {3.0, 8.0, 20.0, 40.0}) {
    SynthConfig c; c.duration_us = 200; c.noise_rms = 0;
    DetectorConfig dc; dc.threshold_db = t;
    Detector d(dc); std::vector<Event> ev;
    auto z = synthesize(c, {burst(50, allcall_si35(), 8000)});
    d.push(z.data(), z.size(), ev); d.flush(ev);
    if (ev.size() != 1 || !ev[0].decoded) std::fprintf(stderr, "  threshold %.0f dB: %zu events\n", t, ev.size());
    CHECK(ev.size() == 1 && ev[0].decoded);
  }
}

// A P6 followed by a carrier much longer than the block look-ahead, anywhere in the stream.
TEST(p6_followed_by_long_carrier_decodes_anywhere) {
  for (double t : {50.0, 3000.0, 6530.0, 6540.0}) {
    SynthConfig c; c.duration_us = 7000; c.noise_rms = 15; c.seed = 9;
    auto bits = build_uplink(allcall_si35());
    auto z = synthesize(c, {burst(t, allcall_si35(), 2000)});
    const long from = long((t + 3.5 + 16.25) * 10);
    for (long i = from; i < from + 1600 && i < long(z.size()); ++i) z[size_t(i)] += cf(300.0f, 150.0f);
    auto ev = run(z, c.fs);
    const bool ok = ev.size() == 1 && ev[0].decoded && bits_equal(ev[0].bits, bits);
    if (!ok) std::fprintf(stderr, "  P1 at %.0f us: %zu events\n", t, ev.size());
    CHECK(ok);
  }
}

// Non-finite or absurd samples (f32 input) must not poison the stream after them.
TEST(non_finite_samples_do_not_poison_the_stream) {
  SynthConfig c; c.duration_us = 20000; c.noise_rms = 20; c.seed = 3;
  auto z = synthesize(c, {burst(100, allcall_si35()), burst(15000, allcall_si35())});
  z[50000] = cf(std::numeric_limits<float>::quiet_NaN(), 0.0f);
  z[50001] = cf(std::numeric_limits<float>::infinity(), 1.0f);
  z[50002] = cf(3e30f, -3e30f);
  auto ev = run(z, c.fs);
  int dec = 0;
  for (auto& e : ev) dec += e.decoded;
  CHECK_EQ(dec, 2);
}

// P2 bridged into the P6 (here: the 0.7 us gap filled, as by a multipath echo), so the detector
// sees one run starting at P2: bits and timing must still be exact.
TEST(p2_merged_into_p6_keeps_bits_and_timing) {
  SynthConfig c; c.duration_us = 120; c.noise_rms = 20; c.seed = 5;
  UplinkSpec s; s.uf = 4; s.address = 0x4D2258; s.di = 3; s.sis = 35;
  auto bits = build_uplink(s);
  auto z = synthesize(c, {burst(40, s, 2000)});
  for (long i = 428; i < 435; ++i) z[size_t(i)] += cf(1000.0f, 0.0f);  // 42.8..43.5 us
  DetectorConfig dc; Detector d(dc); std::vector<Event> ev;
  d.push(z.data(), z.size(), ev); d.flush(ev);
  CHECK_EQ(ev.size(), size_t(1));
  if (ev.empty()) return;
  CHECK(ev[0].width_us > 16.0 && ev[0].width_us < 17.0);  // width of the P6 alone
  CHECK(ev[0].decoded && bits_equal(ev[0].bits, bits));
  CHECK_NEAR(ev[0].p6_start / 10, 43.5, 0.06);
  CHECK(std::isnan(ev[0].p2_db));  // no separate P2 pulse to measure
}

// A very strong interrogation (a radar a few km away) at a low threshold: filter ringing fills
// the P1-P2 and P2-P6 gaps above the threshold. Pulses must still be separated by their dips.
TEST(very_strong_signal_pulses_are_separated) {
  for (double t : {3.0, 8.0}) {
    SynthConfig c; c.duration_us = 120; c.noise_rms = 1; c.seed = 6;
    DetectorConfig dc; dc.threshold_db = t;
    Detector d(dc); std::vector<Event> ev;
    auto z = synthesize(c, {burst(40, allcall_si35(), 5000)});  // ~70 dB above the noise
    d.push(z.data(), z.size(), ev); d.flush(ev);
    CHECK_EQ(ev.size(), size_t(1));
    if (ev.empty()) continue;
    CHECK(ev[0].decoded);
    CHECK_NEAR(ev[0].p6_start / 10, 43.5, 0.06);
    CHECK_NEAR(ev[0].p1_db, 0.0, 1.0);
    CHECK_NEAR(ev[0].p2_db, 0.0, 1.0);
    CHECK_NEAR(ev[0].width_us, 16.4, 0.6);
  }
}
