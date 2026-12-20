// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/crc.hpp"
#include "dump1030/output.hpp"
#include "dump1030/uplink.hpp"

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
