// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include "dump1030/crc.hpp"
#include <random>

using namespace d1030;

// Classic DF17 example: CRC of the first 88 bits equals the 24-bit PI field.
TEST(crc_matches_known_df17_vector) {
  auto bits = hex_to_bits("8D4840D6202CC371C32CE0576098");
  CHECK_EQ(bits.size(), size_t(112));
  CHECK_EQ(crc24(bits.data(), 88), 0x576098u);
  CHECK_EQ(crc24(bits.data(), 112), 0u);  // remainder over the whole frame is zero
}

TEST(hex_bits_roundtrip) {
  auto bits = hex_to_bits("5D3C9A0011");
  CHECK_STR(bits_to_hex(bits.data(), bits.size()), "5D3C9A0011");
}

TEST(address_parity_is_invertible) {
  std::mt19937 rng(1);
  for (int i = 0; i < 2000; ++i) {
    uint32_t a = rng() & 0xFFFFFF;
    CHECK_EQ(ap_inverse(ap_mul(a)), a);
  }
  CHECK_EQ(ap_inverse(ap_mul(0xFFFFFF)), 0xFFFFFFu);
}

TEST(address_parity_is_linear) {
  CHECK_EQ(ap_mul(0x123456 ^ 0x00FF00), ap_mul(0x123456) ^ ap_mul(0x00FF00));
  CHECK_EQ(ap_mul(0), 0u);
}
