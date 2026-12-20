// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/crc.hpp"
#include "dump1030/uplink.hpp"
#include <stdexcept>

using namespace d1030;

TEST(uf11_allcall_with_si_roundtrip) {
  UplinkSpec s; s.uf = 11; s.pr = 1; s.si = 35;
  auto bits = build_uplink(s);
  CHECK_EQ(bits.size(), size_t(56));
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(u.valid);
  CHECK_EQ(u.uf, 11);
  CHECK(u.allcall);
  CHECK_EQ(u.address, 0xFFFFFFu);
  CHECK_EQ(u.pr, 1);
  CHECK_EQ(u.si, 35);
  CHECK_EQ(u.ii, -1);
}

TEST(uf11_allcall_with_ii_roundtrip) {
  UplinkSpec s; s.uf = 11; s.pr = 0; s.ii = 3;
  auto bits = build_uplink(s);
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(u.allcall);
  CHECK_EQ(u.ii, 3);
  CHECK_EQ(u.si, -1);
}

TEST(uf11_with_wrong_parity_is_not_allcall) {
  UplinkSpec s; s.uf = 11; s.ii = 3;
  auto bits = build_uplink(s);
  bits[20] ^= 1;  // corrupt one data bit
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(!u.allcall);
  CHECK(!u.valid);
}

TEST(uf4_rollcall_address_and_sis_roundtrip) {
  UplinkSpec s; s.uf = 4; s.address = 0x4D2258; s.pc = 0; s.rr = 0; s.di = 3; s.sis = 35;
  auto bits = build_uplink(s);
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(u.valid);
  CHECK_EQ(u.uf, 4);
  CHECK_EQ(u.address, 0x4D2258u);
  CHECK_EQ(u.di, 3);
  CHECK_EQ(u.si, 35);
}

TEST(uf5_di0_carries_iis) {
  UplinkSpec s; s.uf = 5; s.address = 0x3C64A7; s.di = 0; s.iis = 7;
  Uplink u = parse_uplink(build_uplink(s).data(), 56);
  CHECK_EQ(u.address, 0x3C64A7u);
  CHECK_EQ(u.ii, 7);
}

TEST(uf20_long_roundtrip) {
  UplinkSpec s; s.uf = 20; s.address = 0x710102; s.di = 1; s.iis = 2; s.ma = {1, 2, 3, 4, 5, 6, 7};
  auto bits = build_uplink(s);
  CHECK_EQ(bits.size(), size_t(112));
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(u.valid);
  CHECK_EQ(u.uf, 20);
  CHECK_EQ(u.address, 0x710102u);
  CHECK_EQ(u.ii, 2);
}

TEST(uf0_and_uf16_fields) {
  UplinkSpec s; s.uf = 0; s.address = 0x440259; s.rl = 1; s.aq = 1; s.ds = 0x30;
  Uplink u = parse_uplink(build_uplink(s).data(), 56);
  CHECK(u.valid); CHECK_EQ(u.rl, 1); CHECK_EQ(u.aq, 1); CHECK_EQ(u.ds, 0x30);
  UplinkSpec l; l.uf = 16; l.address = 0x440259; l.rl = 1;
  Uplink v = parse_uplink(build_uplink(l).data(), 112);
  CHECK(v.valid); CHECK_EQ(v.uf, 16); CHECK_EQ(v.address, 0x440259u);
}

TEST(uf24_elm_detected_from_two_leading_ones) {
  UplinkSpec s; s.uf = 24; s.address = 0x123456;
  auto bits = build_uplink(s);
  CHECK(bits[0] == 1 && bits[1] == 1);
  Uplink u = parse_uplink(bits.data(), 112);
  CHECK_EQ(u.uf, 24);
  CHECK_EQ(u.address, 0x123456u);
}

TEST(length_must_match_format) {
  UplinkSpec s; s.uf = 4; s.address = 0x111111;
  auto bits = build_uplink(s);
  std::vector<uint8_t> longer(bits); longer.resize(112, 0);
  CHECK(!parse_uplink(longer.data(), 112).valid);
}

// Seen on the air at Ferrara: TCAS broadcast (UF16 to FFFFFF, MU starts with UDS 0x32, ends with own address).
TEST(uf16_tcas_broadcast_carries_sender_address) {
  auto bits = hex_to_bits("80800000320000004D248E6F6A44");
  Uplink u = parse_uplink(bits.data(), bits.size());
  CHECK(u.valid);
  CHECK_EQ(u.uf, 16);
  CHECK_EQ(int(u.address), 0xFFFFFF);
  CHECK_EQ(u.uds, 0x32);
  CHECK_EQ(int(u.tcas_addr), 0x4D248E);
}

TEST(parse_rejects_short_unknown_or_null_input) {
  CHECK(!parse_uplink(nullptr, 0).valid);
  std::vector<uint8_t> one{1};
  CHECK(!parse_uplink(one.data(), one.size()).valid);
  std::vector<uint8_t> uf3(56, 0); uf3[3] = 1; uf3[4] = 1;  // UF 3 is not defined
  CHECK(!parse_uplink(uf3.data(), uf3.size()).valid);
  std::vector<uint8_t> z24(24, 0);
  CHECK(!parse_uplink(z24.data(), z24.size()).valid);
}

// Only UF11 parity is checked against a known address; elsewhere the address is merely recovered.
TEST(address_verified_only_for_allcall) {
  UplinkSpec a; a.uf = 11; a.pr = 1; a.si = 35;
  auto b = build_uplink(a);
  CHECK(parse_uplink(b.data(), b.size()).addr_verified);
  UplinkSpec r; r.uf = 4; r.address = 0x4D2258; r.di = 3; r.sis = 35;
  b = build_uplink(r);
  CHECK(!parse_uplink(b.data(), b.size()).addr_verified);
}

TEST(build_rejects_unknown_format) {
  UplinkSpec s; s.uf = 7;
  bool threw = false;
  try { (void)build_uplink(s); } catch (const std::invalid_argument&) { threw = true; }
  CHECK(threw);
}
