// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// iqgen: synthesize 1030 MHz Mode S interrogations as raw IQ for tests.
//   iqgen --rate 10e6 --duration-us 400 --event t_us=50,uf=11,pr=1,si=35 | dump1030 --start-us 0
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "dump1030/crc.hpp"
#include "dump1030/modulator.hpp"
#include "dump1030/uplink.hpp"

using namespace d1030;

namespace {
void usage() {
  std::fprintf(stderr,
               "usage: iqgen [options] > out.iq\n"
               "  --rate HZ --duration-us US --noise RMS --cfo HZ --seed N --format s16|f32\n"
               "  --event k=v,...   keys: t_us uf addr(hex) pr ii si pc rr di iis sis rl aq ds\n"
               "                    amp phase p5 nopreamble ma(hex)\n");
}
[[noreturn]] void bad(const std::string& what) {
  std::fprintf(stderr, "iqgen: %s\n", what.c_str());
  std::exit(2);
}
// Strict parsing: the whole string, finite, within [lo, hi].
double fnum(const std::string& key, const std::string& v, double lo, double hi) {
  char* end = nullptr;
  errno = 0;
  const double x = std::strtod(v.c_str(), &end);
  if (v.empty() || errno || *end != '\0' || !std::isfinite(x) || x < lo || x > hi)
    bad("invalid value '" + v + "' for " + key);
  return x;
}
long inum(const std::string& key, const std::string& v, long lo, long hi, int base = 10) {
  char* end = nullptr;
  errno = 0;
  const long x = std::strtol(v.c_str(), &end, base);
  if (v.empty() || errno || *end != '\0' || x < lo || x > hi) bad("invalid value '" + v + "' for " + key);
  return x;
}
std::vector<uint8_t> hex_bytes(const std::string& h) {
  if (h.size() % 2) bad("ma: odd number of hex digits");
  std::vector<uint8_t> b;
  for (size_t i = 0; i < h.size(); i += 2) b.push_back(uint8_t(inum("ma", h.substr(i, 2), 0, 255, 16)));
  return b;
}
Burst parse_event(const std::string& spec) {
  UplinkSpec s;
  Burst b;
  std::stringstream ss(spec);
  std::string kv;
  while (std::getline(ss, kv, ',')) {
    auto eq = kv.find('=');
    std::string k = kv.substr(0, eq), v = eq == std::string::npos ? "" : kv.substr(eq + 1);
    if (k == "t_us") b.t_us = fnum(k, v, -1e9, 1e12);
    else if (k == "uf") s.uf = int(inum(k, v, 0, 31));
    else if (k == "addr") s.address = uint32_t(inum(k, v, 0, 0xFFFFFF, 16));
    else if (k == "pr") s.pr = int(inum(k, v, 0, 15));
    else if (k == "ii") s.ii = int(inum(k, v, 0, 15));
    else if (k == "si") s.si = int(inum(k, v, 0, 63));
    else if (k == "pc") s.pc = int(inum(k, v, 0, 7));
    else if (k == "rr") s.rr = int(inum(k, v, 0, 31));
    else if (k == "di") s.di = int(inum(k, v, 0, 7));
    else if (k == "iis") s.iis = int(inum(k, v, 0, 15));
    else if (k == "sis") s.sis = int(inum(k, v, 0, 63));
    else if (k == "rl") s.rl = int(inum(k, v, 0, 1));
    else if (k == "aq") s.aq = int(inum(k, v, 0, 1));
    else if (k == "ds") s.ds = int(inum(k, v, 0, 255));
    else if (k == "ma") s.ma = hex_bytes(v);
    else if (k == "amp") b.amplitude = fnum(k, v, 0, 1e7);
    else if (k == "phase") b.phase = fnum(k, v, -1e3, 1e3);
    else if (k == "p5") b.p5_amplitude = fnum(k, v, 0, 1e7);
    else if (k == "nopreamble" && v.empty()) b.preamble = false;
    else bad("unknown or malformed event key '" + kv + "'");
  }
  if (uplink_length(s.uf) == 0) bad("unknown uplink format UF" + std::to_string(s.uf));
  b.bits = build_uplink(s);
  return b;
}
}  // namespace

int main(int argc, char** argv) {
  SynthConfig c;
  std::vector<Burst> bursts;
  std::string fmt = "s16";
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> const char* {
      if (i + 1 >= argc) { usage(); std::exit(2); }
      return argv[++i];
    };
    if (a == "--rate") c.fs = fnum(a, val(), 1e5, 200e6);
    else if (a == "--duration-us") c.duration_us = fnum(a, val(), 0, 60e6);
    else if (a == "--noise") c.noise_rms = fnum(a, val(), 0, 1e7);
    else if (a == "--cfo") c.cfo_hz = fnum(a, val(), -50e6, 50e6);
    else if (a == "--seed") c.seed = uint32_t(inum(a, val(), 0, 4294967295L));
    else if (a == "--format") { fmt = val(); if (fmt != "s16" && fmt != "f32") bad("--format must be s16 or f32"); }
    else if (a == "--event") bursts.push_back(parse_event(val()));
    else if (a == "-h" || a == "--help") { usage(); return 0; }
    else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(); return 2; }
  }
  std::vector<cf> z;
  try {
    z = synthesize(c, bursts);
  } catch (const std::exception& e) {
    bad(e.what());
  }
  if (fmt == "f32") {
    std::fwrite(z.data(), sizeof(cf), z.size(), stdout);
  } else {
    std::vector<int16_t> o(z.size() * 2);
    for (size_t i = 0; i < z.size(); ++i) {
      o[2 * i] = int16_t(std::lround(std::fmax(-32767.f, std::fmin(32767.f, z[i].real()))));
      o[2 * i + 1] = int16_t(std::lround(std::fmax(-32767.f, std::fmin(32767.f, z[i].imag()))));
    }
    std::fwrite(o.data(), sizeof(int16_t), o.size(), stdout);
  }
  if (std::fflush(stdout) != 0 || std::ferror(stdout)) {
    std::fprintf(stderr, "iqgen: write error: %s\n", std::strerror(errno));
    return 1;
  }
  return 0;
}
