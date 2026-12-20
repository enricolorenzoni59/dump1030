// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Mode S CRC and uplink address/parity (AP) helpers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace d1030 {

constexpr uint32_t kGenerator = 0x1FFF409;  // Mode S generator polynomial, 25 bits

// Remainder of D(x)*x^24 mod G over `n` bits (one bit per byte, 0/1).
uint32_t crc24(const uint8_t* bits, size_t n);

// Uplink address parity: top 24 bits of A(x)*G(x). AP = crc24(data) ^ ap_mul(address).
uint32_t ap_mul(uint32_t address);
// Inverse of ap_mul: recovers the address from the overlay crc24(data) ^ AP.
uint32_t ap_inverse(uint32_t overlay);

std::vector<uint8_t> hex_to_bits(const std::string& hex);
std::string bits_to_hex(const uint8_t* bits, size_t n);
uint32_t bits_value(const uint8_t* bits, size_t first, size_t count);

}  // namespace d1030
