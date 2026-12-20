#include "test.hpp"
#include "dump1030/detector.hpp"
#include "dump1030/modulator.hpp"
#include "dump1030/uplink.hpp"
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
