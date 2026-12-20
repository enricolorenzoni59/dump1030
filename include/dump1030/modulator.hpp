// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Synthetic 1030 MHz Mode S interrogations (P1, P2, P6 DPSK, optional P5) for tests and iqgen.
#pragma once
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace d1030 {

using cf = std::complex<float>;

struct Burst {
  double t_us = 0;              // leading edge of P1 (P6 starts 3.5 us later)
  std::vector<uint8_t> bits;    // 56 or 112 data bits (from build_uplink)
  double amplitude = 1000;      // P6 amplitude, linear
  double phase = 0;             // carrier phase, rad
  bool preamble = true;         // emit P1 and P2
  double p5_amplitude = 0;      // side-lobe suppression pulse over the SPR (0 = none)
};

struct SynthConfig {
  double fs = 10e6;
  double duration_us = 100;
  double cfo_hz = 0;
  double noise_rms = 10;        // complex noise, E|n|^2 = noise_rms^2
  uint32_t seed = 1;
  int oversample = 8;
};

std::vector<cf> synthesize(const SynthConfig& c, const std::vector<Burst>& bursts);

}  // namespace d1030
