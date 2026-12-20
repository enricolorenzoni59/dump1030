// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "dump1030/crc.hpp"

#include <array>
#include <stdexcept>

namespace d1030 {

uint32_t crc24(const uint8_t* bits, size_t n) {
  uint32_t r = 0;
  for (size_t i = 0; i < n + 24; ++i) {
    r = (r << 1) | (i < n ? (bits[i] & 1u) : 0u);
    if (r & 0x1000000u) r ^= kGenerator;
  }
  return r & 0xFFFFFFu;
}

uint32_t ap_mul(uint32_t address) {
  uint64_t r = 0;
  for (int i = 0; i < 25; ++i)
    if ((kGenerator >> i) & 1u) r ^= uint64_t(address & 0xFFFFFFu) << i;
  return uint32_t((r >> 24) & 0xFFFFFFu);
}

namespace {
// Row-reduced basis of the linear map ap_mul over GF(2): basis[b] = {value with top bit b, input}.
struct Basis {
  std::array<uint32_t, 24> val{}, tag{};
  std::array<bool, 24> used{};
  Basis() {
    for (int i = 0; i < 24; ++i) {
      uint32_t v = ap_mul(1u << i), t = 1u << i;
      for (int b = 23; b >= 0; --b) {
        if (!((v >> b) & 1u)) continue;
        if (used[b]) { v ^= val[b]; t ^= tag[b]; continue; }
        used[b] = true; val[b] = v; tag[b] = t;
        break;
      }
    }
  }
};
}  // namespace

uint32_t ap_inverse(uint32_t overlay) {
  static const Basis B;
  uint32_t v = overlay & 0xFFFFFFu, t = 0;
  for (int b = 23; b >= 0; --b) {
    if (!((v >> b) & 1u)) continue;
    v ^= B.val[b];  // the map is invertible: every pivot exists
    t ^= B.tag[b];
  }
  return t;
}

std::vector<uint8_t> hex_to_bits(const std::string& hex) {
  std::vector<uint8_t> out;
  for (char c : hex) {
    int v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else throw std::invalid_argument("bad hex digit");
    for (int b = 3; b >= 0; --b) out.push_back(uint8_t((v >> b) & 1));
  }
  return out;
}

std::string bits_to_hex(const uint8_t* bits, size_t n) {
  static const char* d = "0123456789ABCDEF";
  std::string s;
  for (size_t i = 0; i < n; i += 4) {
    int v = 0;
    for (size_t k = 0; k < 4; ++k) v = (v << 1) | (i + k < n ? (bits[i + k] & 1) : 0);
    s.push_back(d[v]);
  }
  return s;
}

uint32_t bits_value(const uint8_t* bits, size_t first, size_t count) {
  uint32_t v = 0;
  for (size_t i = 0; i < count; ++i) v = (v << 1) | (bits[first + i] & 1u);
  return v;
}

}  // namespace d1030
