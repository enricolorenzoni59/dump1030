// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "dump1030/modulator.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace d1030 {

namespace {
constexpr double kPi = 3.14159265358979323846;

// Instantaneous complex baseband of one burst at time t (us), before filtering.
std::complex<double> burst_at(const Burst& b, double t) {
  std::complex<double> v = 0;
  const double rel = t - b.t_us;
  if (b.preamble && ((rel >= 0 && rel < 0.8) || (rel >= 2.0 && rel < 2.8)))
    v += std::polar(b.amplitude, b.phase);
  const double p6 = rel - 3.5;
  const size_t n = b.bits.size();
  const double len = 1.75 + 0.25 * double(n) + 0.5;
  if (p6 >= 0 && p6 < len) {
    double ph = b.phase;
    if (p6 >= 1.25) ph += kPi;  // sync phase reversal
    if (p6 >= 1.75) {
      size_t chips = std::min(n, size_t((p6 - 1.75) / 0.25) + 1);
      for (size_t k = 0; k < chips; ++k)
        if (b.bits[k]) ph += kPi;
    }
    v += std::polar(b.amplitude, ph);
  }
  if (b.p5_amplitude > 0 && p6 >= 0.85 && p6 < 1.65) v += std::polar(b.p5_amplitude, b.phase + kPi / 2);
  return v;
}
}  // namespace

std::vector<cf> synthesize(const SynthConfig& c, const std::vector<Burst>& bursts) {
  if (!(c.fs > 0) || !std::isfinite(c.fs) || !(c.duration_us >= 0) || !std::isfinite(c.duration_us) ||
      c.duration_us * c.fs / 1e6 > 4e9 || !(c.noise_rms >= 0) || !std::isfinite(c.noise_rms) || !std::isfinite(c.cfo_hz))
    throw std::invalid_argument("synthesize: bad rate, duration, noise or cfo");
  for (const auto& b : bursts)
    if (!std::isfinite(b.t_us) || !std::isfinite(b.amplitude) || !std::isfinite(b.phase) || !std::isfinite(b.p5_amplitude))
      throw std::invalid_argument("synthesize: non-finite burst parameter");
  const size_t n = size_t(std::llround(c.duration_us * c.fs / 1e6));
  std::vector<std::complex<double>> acc(n, 0.0);
  const int os = std::max(1, c.oversample);
  const double fo = c.fs * os;
  // Transmit/receive band limit: windowed sinc at fo, cutoff below the output Nyquist.
  const double cutoff = std::min(6e6, 0.42 * c.fs);
  const int half = int(std::ceil(0.6e-6 * fo));
  std::vector<double> h(size_t(2 * half + 1));
  double hs = 0;
  for (int k = -half; k <= half; ++k) {
    double x = 2 * cutoff / fo * k;
    double s = k == 0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
    double w = 0.54 + 0.46 * std::cos(kPi * k / (half + 1));
    h[size_t(k + half)] = s * w;
    hs += s * w;
  }
  for (auto& v : h) v /= hs;

  for (const auto& b : bursts) {
    const double t0 = b.t_us - 1.0, t1 = b.t_us + 3.5 + 1.75 + 0.25 * double(b.bits.size()) + 0.5 + 1.0;
    long i0 = std::max(0L, long(std::floor(t0 * c.fs / 1e6)));
    long i1 = std::min(long(n), long(std::ceil(t1 * c.fs / 1e6)));
    for (long i = i0; i < i1; ++i) {
      std::complex<double> y = 0;
      for (int k = -half; k <= half; ++k) {
        double t = (double(i) * os - k) / fo * 1e6;  // us
        y += h[size_t(k + half)] * burst_at(b, t);
      }
      acc[size_t(i)] += y;
    }
  }
  std::mt19937 rng(c.seed);
  // normal_distribution needs a positive sigma: no noise at all when noise_rms == 0
  std::normal_distribution<double> g(0.0, c.noise_rms > 0 ? c.noise_rms / std::sqrt(2.0) : 1.0);
  std::vector<cf> out(n);
  for (size_t i = 0; i < n; ++i) {
    double t = double(i) / c.fs;
    auto v = acc[i] * std::polar(1.0, 2 * kPi * c.cfo_hz * t);
    if (c.noise_rms > 0) v += std::complex<double>(g(rng), g(rng));
    out[i] = cf(float(v.real()), float(v.imag()));
  }
  return out;
}

}  // namespace d1030
