// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "dump1030/detector.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>

namespace d1030 {

namespace {
constexpr double kPi = 3.14159265358979323846;

cf interp(const std::vector<cf>& z, double t) {
  if (t < 0) t = 0;
  size_t i = size_t(t);
  if (i + 1 >= z.size()) return z.back();
  float f = float(t - double(i));
  return z[i] * (1.0f - f) + z[i + 1] * f;
}

struct Run { long s, e; bool open = false; };  // open: still on at the end of the look-ahead
}  // namespace

Detector::Detector(const DetectorConfig& c) : c_(c), us_(c.fs / 1e6) {
  block_ = size_t(1) << 16;
  head_ = size_t(std::ceil(8.0 * us_));
  tail_ = size_t(std::ceil(40.0 * us_));
  smooth_ = std::max(2, int(std::lround(0.3 * us_)));
  // Receive filter for demodulation: windowed sinc, cutoff 4.5 MHz (or below Nyquist).
  const double cutoff = std::min(4.5e6, 0.45 * c.fs);
  const int half = std::max(3, int(std::lround(1.5 * us_)));
  double sum = 0;
  for (int k = -half; k <= half; ++k) {
    double x = 2 * cutoff / c.fs * k;
    double s = k == 0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
    double w = 0.54 + 0.46 * std::cos(kPi * k / (half + 1));
    taps_.push_back(float(s * w));
    sum += s * w;
  }
  for (auto& v : taps_) v = float(v / sum);
  // median / 10th percentile of the smoothed noise envelope, for short captures where the median
  // is taken by the signal. Measured on deterministic complex Gaussian noise smoothed like env.
  {
    std::mt19937 rng(12345);
    std::normal_distribution<float> g(0.0f, 1.0f);
    const size_t N = 60000, L = size_t(smooth_);
    std::vector<float> mag(N), env(N);
    for (auto& m : mag) m = std::abs(cf(g(rng), g(rng)));
    double acc = 0;
    for (size_t i = 0; i < N; ++i) {
      acc += mag[i];
      if (i >= L) acc -= mag[i - L];
      env[i] = float(acc / double(std::min(i + 1, L)));
    }
    std::vector<float> e(env.begin() + long(L), env.end());
    std::nth_element(e.begin(), e.begin() + long(e.size() / 2), e.end());
    const double med = e[e.size() / 2];
    std::nth_element(e.begin(), e.begin() + long(e.size() / 10), e.end());
    q10_ratio_ = med / std::max(1e-9, double(e[e.size() / 10]));
  }
}

void Detector::push(const cf* z, size_t n, std::vector<Event>& out) {
  const size_t old = buf_.size();
  buf_.insert(buf_.end(), z, z + n);
  // corrupt samples (NaN, inf, absurd magnitudes from a bad f32 source) become silence
  for (size_t i = old; i < buf_.size(); ++i) {
    const cf v = buf_[i];
    if (!std::isfinite(v.real()) || !std::isfinite(v.imag()) || std::fabs(v.real()) > 1e9f || std::fabs(v.imag()) > 1e9f) {
      buf_[i] = cf(0.0f, 0.0f);
      ++n_bad_;
    }
  }
  while (base_ + buf_.size() >= (next_block_ + 1) * block_ + tail_) {
    process_block(next_block_, false, out);
    ++next_block_;
    // keep look-back samples for the next block
    uint64_t keep_from = next_block_ * block_ - std::min<uint64_t>(next_block_ * block_, head_ + size_t(smooth_));
    if (keep_from > base_) {
      buf_.erase(buf_.begin(), buf_.begin() + long(keep_from - base_));
      base_ = keep_from;
    }
  }
}

void Detector::flush(std::vector<Event>& out) {
  while (next_block_ * block_ < base_ + buf_.size()) {
    process_block(next_block_, true, out);
    ++next_block_;
  }
}

void Detector::process_block(uint64_t b, bool final, std::vector<Event>& out) {
  const uint64_t bs = b * block_, end_abs = base_ + buf_.size();
  const uint64_t be = std::min(bs + block_, end_abs);
  const uint64_t r0 = bs > base_ + head_ ? bs - head_ : base_;
  const uint64_t r1 = std::min(end_abs, be + tail_);
  if (be <= bs) return;
  (void)final;
  // smoothed envelope over [r0, r1)
  const size_t n = size_t(r1 - r0), off = size_t(r0 - base_);
  std::vector<float> env(n);
  {
    double acc = 0;
    std::vector<float> mag(n);
    for (size_t i = 0; i < n; ++i) mag[i] = std::abs(buf_[off + i]);
    const size_t L = size_t(smooth_);
    for (size_t i = 0; i < n; ++i) {
      acc += mag[i];
      if (i >= L) acc -= mag[i - L];
      size_t cnt = std::min(i + 1, L);
      // centred moving average
      size_t j = i >= L / 2 ? i - L / 2 : 0;
      env[j] = float(acc / double(cnt));
    }
  }
  // noise: median envelope of this block (deterministic per block, independent of chunking).
  // A short final block may be mostly signal: then keep the previous block's estimate.
  {
    std::vector<float> s;
    for (uint64_t a = bs; a < be; a += 3) s.push_back(env[size_t(a - r0)]);
    std::nth_element(s.begin(), s.begin() + long(s.size() / 2), s.end());
    const double m = s[s.size() / 2];
    if (be - bs >= block_ / 2 || noise_ <= 0) noise_ = m;
    else noise_ = std::min(noise_, m);
  }
  // A short final block with no history: use a low quantile so the burst is not taken as noise.
  if (be - bs < block_ / 2 && b == 0) {
    std::vector<float> s(env.begin(), env.end());
    std::nth_element(s.begin(), s.begin() + long(s.size() / 10), s.end());
    noise_ = std::max(1e-9, double(s[s.size() / 10]) * q10_ratio_);
  }
  // A noiseless block (synthetic data, digital loopback) has a ~zero median: the threshold would
  // sit in the filter ringing and merge everything. Only then (median > 80 dB under the peak, which
  // no real ADC gives) put the floor 40 dB under the peak.
  const double peak = double(*std::max_element(env.begin(), env.end()));
  const bool noiseless = noise_ < peak * 1e-4;
  const double noise_used = noiseless ? peak * 1e-2 : noise_;
  // noiseless: detect 20 dB under the peak at most, whatever the threshold (else nothing passes)
  const float thr = float(noise_used * std::pow(10.0, (noiseless ? std::min(c_.threshold_db, 20.0) : c_.threshold_db) / 20.0));
  // runs above threshold, merging short dips (phase reversals)
  std::vector<Run> runs;
  // Bridge the short envelope dips at DPSK phase reversals, but only inside a run that is already
  // >= 1.2 us long (P6 holds a constant phase for 1.25 us before the SPR); P1/P2 last 0.8 us and are
  // followed by a 0.7 us gap, so a P2 is never joined to the P6 that follows it.
  const long merge_short = std::max(1L, std::lround(0.2 * us_)), merge = std::lround(0.35 * us_),
             min_run_to_merge = std::lround(1.2 * us_);
  long cur_s = -1, last_on = -1;
  for (size_t i = 0; i < n; ++i) {
    if (env[i] > thr) {
      if (cur_s < 0) cur_s = long(i);
      else if (long(i) - last_on > merge_short &&
               (long(i) - last_on > merge || last_on + 1 - cur_s < min_run_to_merge)) {
        runs.push_back({cur_s, last_on + 1});
        cur_s = long(i);
      }
      last_on = long(i);
    }
  }
  if (cur_s >= 0) runs.push_back({cur_s, last_on + 1, last_on + 1 >= long(n)});
  // Strong signals: filter ringing can keep the P1-P2 and P2-P6 gaps above the threshold. Split a
  // run where the envelope stays 10 dB under the run's peak for more than 0.4 us (DPSK phase
  // reversal dips are much shorter, and P1/P2 gaps are 1.2 and 0.7 us).
  {
    std::vector<Run> split;
    const long min_dip = std::lround(0.4 * us_);
    for (const auto& r : runs) {
      const float pk = *std::max_element(env.begin() + r.s, env.begin() + r.e);
      const float lo = pk * 0.316f;
      long s0 = r.s, dip_s = -1;
      for (long i = r.s; i < r.e; ++i) {
        if (env[size_t(i)] < lo) {
          if (dip_s < 0) dip_s = i;
        } else {
          if (dip_s >= 0 && i - dip_s > min_dip && dip_s > s0) { split.push_back({s0, dip_s, false}); s0 = i; }
          dip_s = -1;
        }
      }
      split.push_back({s0, (dip_s >= 0 && r.e - dip_s > min_dip && !r.open) ? dip_s : r.e, r.open});
    }
    // trim each pulse to where it is within 10 dB of its own peak (ringing at the edges of a
    // strong pulse otherwise moves its start; weak pulses are unaffected: their -10 dB point is
    // under the threshold already)
    for (auto& q : split) {
      const float pk = *std::max_element(env.begin() + q.s, env.begin() + q.e);
      const float lo = pk * 0.316f;
      while (q.s + 1 < q.e && env[size_t(q.s)] < lo) ++q.s;
      while (!q.open && q.e - 1 > q.s && env[size_t(q.e - 1)] < lo) --q.e;
    }
    runs.swap(split);
  }
  auto peak_env = [&](const Run& r) { return double(*std::max_element(env.begin() + r.s, env.begin() + r.e)); };
  auto median_env = [&](const Run& r) {
    std::vector<float> v(env.begin() + r.s, env.begin() + r.e);
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return double(v[v.size() / 2]);
  };
  for (const auto& r : runs) {
    const uint64_t s_abs = r0 + uint64_t(r.s);
    // Ownership: the neighbouring block may place the edge a little differently (its own noise
    // estimate), so accept a margin on both sides and drop the duplicate by P6 time below.
    const uint64_t margin = uint64_t(2.0 * us_);
    if (s_abs + margin < bs || s_abs >= be + margin) continue;
    const double w = double(r.e - r.s) / us_;
    const bool nominal = !r.open && ((w > 14.5 && w < 19.0) || (w > 28.5 && w < 33.0));
    // A P6 followed by other signal (another pulse, a carrier tail) gives a longer run: try it
    // as a 56- then a 112-bit P6 with the nominal end, but only behind a P1/P2 preamble.
    const bool longer = !nominal && w >= 19.0;  // includes runs still on at the end of the look-ahead
    if (!nominal && !longer) continue;
    // P1 at -3.5 us, P2 at -1.5 us from the P6 leading edge
    const double tol = 0.3 * us_;
    const Run* p1 = nullptr; const Run* p2 = nullptr;
    bool p2_merged = false;  // run starts with P2 (P1 2.0 us before it, no separate P2)
    for (const auto& q : runs) {
      const double dw = double(q.e - q.s) / us_;
      if (dw < 0.4 || dw > 1.7) continue;  // 0.8 us pulses widen at strong SNR (low threshold)
      const double dt = double(q.s - r.s);
      if (std::fabs(dt + 3.5 * us_) < tol) p1 = &q;
      if (std::fabs(dt + 1.5 * us_) < tol) p2 = &q;
      if (std::fabs(dt + 2.0 * us_) < tol) { p1 = &q; p2_merged = true; }
    }
    if (p2_merged && p2) p2_merged = false;
    if (longer && !(p1 && (p2 || p2_merged))) continue;
    Run rr = r;
    Event ev;
    if (nominal) ev = demod(s_abs, r0 + uint64_t(r.e));
    // Not decoded as measured (or too long to be a P6): behind a preamble, try the nominal P6
    // lengths. A 56-bit P6 plus a tail can measure like a 112-bit one.
    if (!nominal || (!ev.decoded && p1 && (p2 || p2_merged))) {
      Event first = ev;
      const double lead = p2_merged ? 1.5 : 0.0;  // P2 + gap in front of the P6
      for (double len_us : {16.6, 30.6}) {
        if (lead + len_us > w + 0.5) break;
        rr.e = r.s + long(std::lround((lead + len_us) * us_));
        ev = demod(s_abs, r0 + uint64_t(rr.e));
        if (ev.decoded) break;
      }
      if (!ev.decoded) {
        if (!nominal) continue;  // only decoded P6s are reported from longer runs
        ev = first;
        rr = r;
      }
    }
    ev.width_us = ev.decoded ? (double(r0 + uint64_t(rr.e)) - ev.p6_start) / us_ : w;
    const double lvl = median_env(rr);
    ev.snr_db = 20 * std::log10(lvl / std::max(noise_used, 1e-9));
    if (p1 && !p2_merged) ev.p1_db = 20 * std::log10(peak_env(*p1) / lvl);
    if (p2) ev.p2_db = 20 * std::log10(peak_env(*p2) / lvl);
    // the event belongs to this block if its P6 edge does; duplicates from the overlap are dropped
    const double t = ev.p6_start;
    const bool mine = (t >= double(bs) - double(margin) / 2 || b == 0) && (t < double(be) + double(margin) / 2 || final);
    if (!mine || std::fabs(t - last_emitted_) < 4.0 * us_) continue;
    ++n_p6_;
    ev.sample = uint64_t(std::llround(std::max(0.0, ev.p6_start)));
    if (ev.decoded || c_.report_undecoded) { last_emitted_ = t; out.push_back(std::move(ev)); }
  }
}

Event Detector::demod(uint64_t s_abs, uint64_t e_abs) const {
  Event ev;
  ev.sample = s_abs;
  ev.p6_start = double(s_abs);
  const double w = double(e_abs - s_abs) / us_;
  ev.nbits = w < 23 ? 56 : 112;
  // filtered copy of the segment
  const long pad = long(std::ceil(4.0 * us_)), half = long(taps_.size() / 2);
  const long a = std::max(0L, long(s_abs - base_) - pad), bnd = std::min(long(buf_.size()), long(e_abs - base_) + pad);
  std::vector<cf> zf(size_t(bnd - a));
  for (long i = a; i < bnd; ++i) {
    cf acc = 0;
    for (long k = -half; k <= half; ++k) {
      long j = i - k;
      if (j >= 0 && j < long(buf_.size())) acc += taps_[size_t(k + half)] * buf_[size_t(j)];
    }
    zf[size_t(i - a)] = acc;
  }
  const double s = double(long(s_abs - base_) - a), e = double(long(e_abs - base_) - a);
  // carrier offset from the squared signal (removes the 180 degree reversals)
  std::complex<double> acc = 0;
  cf prev = 0;
  bool first = true;
  for (long i = long(s + 0.4 * us_); i < long(e - 0.4 * us_); ++i) {
    cf q = zf[size_t(i)] * zf[size_t(i)];
    if (!first) acc += std::complex<double>(q * std::conj(prev));
    prev = q; first = false;
  }
  const double wr = std::arg(acc) / 2;  // rad/sample
  ev.cfo_hz = wr * c_.fs / (2 * kPi);
  for (size_t i = 0; i < zf.size(); ++i) zf[i] *= std::polar(1.0f, float(-wr * double(i)));
  // try first-reversal positions 1.40..3.90 us after the run start; vote on identical messages
  struct Cand { int votes = 0; double tsum = 0; std::vector<double> confs; };
  std::map<std::vector<uint8_t>, Cand> cands;
  const int nb = ev.nbits;
  std::vector<uint8_t> bits(static_cast<size_t>(nb), uint8_t(0));
  for (int step = 0; step <= 100; ++step) {
    const double t0us = 1.40 + 0.025 * step;  // first data reversal 1.75 us after the P6 edge (+ a merged P2)
    const double t0 = s + t0us * us_;
    if (t0 + (0.25 * nb + 0.2) * us_ >= double(zf.size()) - 2) continue;
    double csum = 0;
    for (int k = 0; k < nb; ++k) {
      const double tk = t0 + 0.25 * k * us_;
      cf x = interp(zf, tk - 0.125 * us_), y = interp(zf, tk + 0.125 * us_);
      double d = double(std::real(y * std::conj(x))) / (double(std::abs(x) * std::abs(y)) + 1e-12);
      bits[size_t(k)] = d < 0 ? 1 : 0;
      csum += std::fabs(d);
    }
    // the sync phase reversal must sit 0.5 us before the first data chip, with no reversal in between
    auto rev = [&](double at) {
      cf x = interp(zf, at - 0.125 * us_), y = interp(zf, at + 0.125 * us_);
      return double(std::real(y * std::conj(x))) / (double(std::abs(x) * std::abs(y)) + 1e-12);
    };
    if (rev(t0 - 0.5 * us_) > -0.3 || rev(t0 - 0.25 * us_) < 0.3) continue;
    // constant phase before the SPR, and the bit timing must put the pulse centre where it was
    // detected (edges are smeared symmetrically by the envelope smoothing, the centre is not)
    if (rev(t0 - 1.0 * us_) < 0.3 || rev(t0 - 1.25 * us_) < 0.3) continue;
    // the trailing edge always belongs to P6 (a P2 may have been merged in front): it must sit
    // 0.5 us after the last chip, smeared late by the envelope smoothing
    // compare energy just before and just after the expected end (robust when a weak
    // pulse's tail dips under the detection threshold)
    {
      const double end = t0 + (0.25 * nb + 0.5) * us_;
      auto power = [&](double a0, double a1) {
        double p = 0; int k = 0;
        for (long i = long(a0); i < long(a1) && i < long(zf.size()); ++i, ++k) p += std::norm(zf[size_t(i)]);
        return k ? p / k : 0.0;
      };
      const double in = power(end - 0.7 * us_, end - 0.2 * us_), out = power(end + 0.25 * us_, end + 0.75 * us_);
      if (in < 4.0 * out) continue;            // signal must stop near the expected end (> 6 dB step)
      if (e > end + 0.8 * us_) continue;       // and must not run on well past it (low threshold: smeared tail)
      // A long P6 keeps its level where a short one ends. If the power drops there, this is a
      // 56-bit P6 followed by something else, read with a timing slip: not a 112-bit message.
      // A P6 roughly holds its level from edge to end. A slipped reading of a short P6 followed
      // by a weaker tail sees a deep step inside the would-be P6: reject when any 1 us window
      // falls 9 dB under the median window. Real P6s can fade by ~6.6 dB along the pulse (seen
      // off the air, UF0), and phase-reversal dips average out over 1 us; the E200 loopback
      // tail that caused slipped reads was 13 dB down.
      {
        std::vector<double> wp;
        for (double a0 = t0 - 1.25 * us_; a0 + 1.0 * us_ <= end - 0.5 * us_; a0 += 0.5 * us_)
          wp.push_back(power(a0, a0 + 1.0 * us_));
        if (wp.size() >= 4) {
          std::vector<double> sorted = wp;
          std::nth_element(sorted.begin(), sorted.begin() + long(sorted.size() / 2), sorted.end());
          const double med = sorted[sorted.size() / 2];
          if (*std::min_element(wp.begin(), wp.end()) < 0.125 * med) continue;
        }
      }
    }
    Uplink u = parse_uplink(bits.data(), bits.size());
    if (!u.valid) continue;
    auto& c = cands[bits];
    ++c.votes; c.tsum += t0; c.confs.push_back(csum / nb);
  }
  const std::vector<uint8_t>* best = nullptr;
  const Cand* bc = nullptr;
  for (const auto& kv : cands) {
    const double cm = *std::max_element(kv.second.confs.begin(), kv.second.confs.end());
    if (!bc || kv.second.votes > bc->votes ||
        (kv.second.votes == bc->votes && cm > *std::max_element(bc->confs.begin(), bc->confs.end()))) {
      best = &kv.first; bc = &kv.second;
    }
  }
  if (!best) return ev;
  ev.bits = *best;
  ev.msg = parse_uplink(best->data(), best->size());
  ev.votes = bc->votes;
  ev.conf = *std::max_element(bc->confs.begin(), bc->confs.end());
  ev.decoded = bc->votes >= c_.min_votes;
  // first data reversal sits 1.75 us after the P6 leading edge
  ev.p6_start = double(a) + double(base_) + bc->tsum / bc->votes - 1.75 * us_;
  return ev;
}

}  // namespace d1030
