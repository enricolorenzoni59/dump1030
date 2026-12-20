// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// iqgen: synthesize 1030 MHz Mode S interrogations as raw IQ for tests.
//   iqgen --rate 10e6 --duration-us 400 --event t_us=50,uf=11,pr=1,si=35 | dump1030 --start-us 0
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
std::vector<uint8_t> hex_bytes(const std::string& h) {
  std::vector<uint8_t> b;
  for (size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(uint8_t(std::stoul(h.substr(i, 2), nullptr, 16)));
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
    if (k == "t_us") b.t_us = std::stod(v);
    else if (k == "uf") s.uf = std::stoi(v);
    else if (k == "addr") s.address = uint32_t(std::stoul(v, nullptr, 16));
    else if (k == "pr") s.pr = std::stoi(v);
    else if (k == "ii") s.ii = std::stoi(v);
    else if (k == "si") s.si = std::stoi(v);
    else if (k == "pc") s.pc = std::stoi(v);
    else if (k == "rr") s.rr = std::stoi(v);
    else if (k == "di") s.di = std::stoi(v);
    else if (k == "iis") s.iis = std::stoi(v);
    else if (k == "sis") s.sis = std::stoi(v);
    else if (k == "rl") s.rl = std::stoi(v);
    else if (k == "aq") s.aq = std::stoi(v);
    else if (k == "ds") s.ds = std::stoi(v);
    else if (k == "ma") s.ma = hex_bytes(v);
    else if (k == "amp") b.amplitude = std::stod(v);
    else if (k == "phase") b.phase = std::stod(v);
    else if (k == "p5") b.p5_amplitude = std::stod(v);
    else if (k == "nopreamble") b.preamble = false;
    else { std::fprintf(stderr, "unknown event key %s\n", k.c_str()); std::exit(2); }
  }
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
    if (a == "--rate") c.fs = std::atof(val());
    else if (a == "--duration-us") c.duration_us = std::atof(val());
    else if (a == "--noise") c.noise_rms = std::atof(val());
    else if (a == "--cfo") c.cfo_hz = std::atof(val());
    else if (a == "--seed") c.seed = uint32_t(std::atoi(val()));
    else if (a == "--format") fmt = val();
    else if (a == "--event") bursts.push_back(parse_event(val()));
    else if (a == "-h" || a == "--help") { usage(); return 0; }
    else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(); return 2; }
  }
  auto z = synthesize(c, bursts);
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
  return 0;
}
