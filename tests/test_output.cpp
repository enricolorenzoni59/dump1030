// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/crc.hpp"
#include "dump1030/output.hpp"
#include "dump1030/uplink.hpp"
#include <cstdint>

using namespace d1030;

namespace {
Event sample_event() {
  UplinkSpec s; s.uf = 11; s.pr = 1; s.si = 35;
  Event e;
  e.bits = build_uplink(s);
  e.msg = parse_uplink(e.bits.data(), e.bits.size());
  e.decoded = true; e.nbits = 56; e.sample = 123456789; e.p6_start = 123456789.25;
  e.width_us = 16.3; e.snr_db = 18.64; e.cfo_hz = -1840.4; e.conf = 0.973; e.votes = 8;
  e.p1_db = -0.42; e.p2_db = -0.38;
  return e;
}
}  // namespace

TEST(json_line_for_allcall) {
  std::string j = format_json(sample_event(), 1797789123456789250LL);
  CHECK_STR(j,
            "{\"type\":\"uplink\",\"t_us\":1797789123456789.250,\"sample\":123456789,\"fmt\":\"P6\",\"bits\":56,"
            "\"uf\":11,\"hex\":\"" + bits_to_hex(sample_event().bits.data(), 56) + "\","
            "\"addr\":\"FFFFFF\",\"addr_verified\":true,\"allcall\":true,\"snr_db\":18.6,\"width_us\":16.30,\"cfo_hz\":-1840,"
            "\"conf\":0.973,\"votes\":8,\"p1_db\":-0.4,\"p2_db\":-0.4,\"pr\":1,\"si\":35}");
}

TEST(avr_line_uses_12mhz_ticks) {
  // 123456789.25 samples at 10 Msps = 12.345678925 s = 148148147 ticks of 12 MHz
  std::string a = format_avr(sample_event(), 10e6);
  CHECK_STR(a, "@" + std::string("000008D48FB3") + bits_to_hex(sample_event().bits.data(), 56) + ";");
}

// Exact decimal microseconds -> int64 ns, no double rounding (a Unix time in us has 16 digits).
TEST(parse_us_to_ns_is_exact_and_bounded) {
  int64_t ns = 0;
  CHECK(parse_us_to_ns("1797789123456789.001", ns)); CHECK_EQ(ns, 1797789123456789001LL);
  CHECK(parse_us_to_ns("1797789123456789.125", ns)); CHECK_EQ(ns, 1797789123456789125LL);
  CHECK(parse_us_to_ns("1797789123456789.999", ns)); CHECK_EQ(ns, 1797789123456789999LL);
  CHECK(parse_us_to_ns("0", ns)); CHECK_EQ(ns, 0LL);
  CHECK(parse_us_to_ns("-2.5", ns)); CHECK_EQ(ns, -2500LL);
  CHECK(parse_us_to_ns("12.", ns)); CHECK_EQ(ns, 12000LL);
  CHECK(!parse_us_to_ns("1e15", ns));
  CHECK(!parse_us_to_ns("1.0001", ns));      // below 1 ns
  CHECK(!parse_us_to_ns("9000000000000000", ns));  // beyond +-4e15 us (int64 ns headroom)
  CHECK(!parse_us_to_ns("", ns));
  CHECK(!parse_us_to_ns("12a", ns));
  CHECK(!parse_us_to_ns("nan", ns));
}

TEST(format_ns_handles_int64_extremes) {
  CHECK_STR(format_ns_as_us(INT64_MIN), "-9223372036854775.808");
  CHECK_STR(format_ns_as_us(INT64_MAX), "9223372036854775.807");
  CHECK_STR(format_ns_as_us(-1), "-0.001");
}
