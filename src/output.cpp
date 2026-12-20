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
  const uint64_t a = neg ? uint64_t(0) - uint64_t(t_ns) : uint64_t(t_ns);  // no overflow for INT64_MIN
  std::snprintf(b, sizeof b, "%s%llu.%03llu", neg ? "-" : "", (unsigned long long)(a / 1000),
                (unsigned long long)(a % 1000));
  return b;
}

bool parse_us_to_ns(const char* s, int64_t& ns) {
  if (!s || !*s) return false;
  bool neg = false;
  if (*s == '-' || *s == '+') neg = *s++ == '-';
  uint64_t whole = 0;
  int digits = 0;
  for (; *s >= '0' && *s <= '9'; ++s, ++digits) {
    whole = whole * 10 + uint64_t(*s - '0');
    if (whole > 4000000000000000ULL) return false;
  }
  uint64_t frac = 0;
  int fd = 0;
  if (*s == '.') {
    for (++s; *s >= '0' && *s <= '9'; ++s, ++fd) {
      if (fd == 3) return false;  // finer than 1 ns
      frac = frac * 10 + uint64_t(*s - '0');
    }
  }
  if (*s != '\0' || (digits == 0 && fd == 0)) return false;
  for (int k = fd; k < 3; ++k) frac *= 10;
  const int64_t v = int64_t(whole * 1000 + frac);
  ns = neg ? -v : v;
  return true;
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
