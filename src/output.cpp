// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "dump1030/output.hpp"

#include <cmath>
#include <cstdio>

#include "dump1030/crc.hpp"

namespace d1030 {

std::string format_ns_as_us(int64_t t_ns) {
  char b[48];
  const bool neg = t_ns < 0;
  const uint64_t a = neg ? uint64_t(-t_ns) : uint64_t(t_ns);
  std::snprintf(b, sizeof b, "%s%llu.%03llu", neg ? "-" : "", (unsigned long long)(a / 1000),
                (unsigned long long)(a % 1000));
  return b;
}

std::string format_json(const Event& e, int64_t t_ns) {
  std::string s;
  char b[128];
  auto add = [&](const char* fmt, auto... v) { std::snprintf(b, sizeof b, fmt, v...); s += b; };
  s += "{\"type\":\"uplink\",\"t_us\":" + format_ns_as_us(t_ns);
  add(",\"sample\":%llu,\"fmt\":\"P6\",\"bits\":%d", (unsigned long long)e.sample, e.nbits);
  if (e.decoded || !e.bits.empty()) {
    add(",\"uf\":%d,\"hex\":\"", e.msg.uf);
    s += bits_to_hex(e.bits.data(), e.bits.size()) + "\"";
    add(",\"addr\":\"%06X\"", e.msg.address);
    s += e.msg.addr_verified ? ",\"addr_verified\":true" : ",\"addr_verified\":false";
    if (e.msg.uf == 11) s += e.msg.allcall ? ",\"allcall\":true" : ",\"allcall\":false";
  }
  if (!e.decoded) s += ",\"decoded\":false";
  add(",\"snr_db\":%.1f,\"width_us\":%.2f,\"cfo_hz\":%.0f,\"conf\":%.3f,\"votes\":%d", e.snr_db, e.width_us, e.cfo_hz,
      e.conf, e.votes);
  if (!std::isnan(e.p1_db)) add(",\"p1_db\":%.1f", e.p1_db);
  if (!std::isnan(e.p2_db)) add(",\"p2_db\":%.1f", e.p2_db);
  const Uplink& u = e.msg;
  const std::pair<const char*, int> f[] = {{"pr", u.pr}, {"ii", u.ii}, {"si", u.si}, {"pc", u.pc}, {"rr", u.rr},
                                           {"di", u.di}, {"sd", u.sd}, {"rl", u.rl}, {"aq", u.aq}, {"ds", u.ds}};
  for (const auto& kv : f)
    if (kv.second >= 0) add(",\"%s\":%d", kv.first, kv.second);
  if (u.uds >= 0) add(",\"uds\":%d", u.uds);
  if (u.tcas_addr >= 0) add(",\"tcas_addr\":\"%06X\"", unsigned(u.tcas_addr));
  s += "}";
  return s;
}

std::string format_avr(const Event& e, double fs) {
  const unsigned long long ticks = (unsigned long long)std::llround(e.p6_start / fs * 12e6) & 0xFFFFFFFFFFFFULL;
  char b[24];
  std::snprintf(b, sizeof b, "@%012llX", ticks);
  return std::string(b) + bits_to_hex(e.bits.data(), e.bits.size()) + ";";
}

}  // namespace d1030
