// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "dump1030/uplink.hpp"

#include <stdexcept>
#include <string>

#include "dump1030/crc.hpp"

namespace d1030 {

int uplink_length(int uf) {
  switch (uf) {
    case 0: case 4: case 5: case 11: return 56;
    case 16: case 20: case 21: case 24: return 112;
    default: return 0;
  }
}

bool bits_equal(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) { return a == b; }

namespace {
void put(std::vector<uint8_t>& b, size_t first, size_t count, uint32_t v) {
  for (size_t i = 0; i < count; ++i) b[first + i] = uint8_t((v >> (count - 1 - i)) & 1u);
}
void put_bytes(std::vector<uint8_t>& b, size_t first, size_t count, const std::vector<uint8_t>& bytes) {
  for (size_t i = 0; i < count; ++i) {
    size_t byte = i / 8;
    b[first + i] = byte < bytes.size() ? uint8_t((bytes[byte] >> (7 - i % 8)) & 1u) : 0;
  }
}
uint32_t sd_field(const UplinkSpec& s) {
  if (s.di == 3) return (uint32_t(s.sis & 0x3F) << 10) | uint32_t(s.sd_rest & 0x3FF);
  return (uint32_t(s.iis & 0xF) << 12) | uint32_t(s.sd_rest & 0xFFF);
}
}  // namespace

std::vector<uint8_t> build_uplink(const UplinkSpec& s) {
  const int n = uplink_length(s.uf);
  if (n == 0) throw std::invalid_argument("unknown uplink format UF" + std::to_string(s.uf));
  std::vector<uint8_t> b(size_t(n), 0);
  uint32_t addr = s.address & 0xFFFFFF;
  switch (s.uf) {
    case 0:
      put(b, 0, 5, 0); put(b, 8, 1, uint32_t(s.rl)); put(b, 13, 1, uint32_t(s.aq)); put(b, 14, 8, uint32_t(s.ds));
      break;
    case 4: case 5: case 20: case 21:
      put(b, 0, 5, uint32_t(s.uf)); put(b, 5, 3, uint32_t(s.pc)); put(b, 8, 5, uint32_t(s.rr));
      put(b, 13, 3, uint32_t(s.di)); put(b, 16, 16, sd_field(s));
      if (n == 112) put_bytes(b, 32, 56, s.ma);
      break;
    case 11: {
      addr = 0xFFFFFF;
      uint32_t ic = 0, cl = 0;
      if (s.si > 0) { ic = uint32_t(s.si % 16); cl = uint32_t(s.si / 16 + 1); }
      else if (s.ii >= 0) { ic = uint32_t(s.ii); cl = 0; }
      put(b, 0, 5, 11); put(b, 5, 4, uint32_t(s.pr)); put(b, 9, 4, ic); put(b, 13, 3, cl);
      break;
    }
    case 16:
      put(b, 0, 5, 16); put(b, 8, 1, uint32_t(s.rl)); put(b, 13, 1, uint32_t(s.aq)); put_bytes(b, 32, 56, s.ma);
      break;
    case 24:
      put(b, 0, 2, 3); put_bytes(b, 8, 80, s.ma);
      break;
    default:
      break;
  }
  const size_t dn = b.size() - 24;
  put(b, dn, 24, crc24(b.data(), dn) ^ ap_mul(addr));
  return b;
}

Uplink parse_uplink(const uint8_t* bits, size_t nbits) {
  Uplink u;
  u.nbits = int(nbits);
  if (bits == nullptr || (nbits != 56 && nbits != 112)) return u;
  u.uf = (bits[0] && bits[1]) ? 24 : int(bits_value(bits, 0, 5));
  if (uplink_length(u.uf) != int(nbits)) return u;
  const size_t dn = nbits - 24;
  u.ap = bits_value(bits, dn, 24);
  u.overlay = crc24(bits, dn) ^ u.ap;
  u.address = ap_inverse(u.overlay);
  switch (u.uf) {
    case 11: {
      u.allcall = u.overlay == ap_mul(0xFFFFFF);
      u.addr_verified = u.allcall;
      u.pr = int(bits_value(bits, 5, 4));
      int ic = int(bits_value(bits, 9, 4)), cl = int(bits_value(bits, 13, 3));
      if (cl == 0) u.ii = ic;
      else if (cl <= 4) u.si = ic + 16 * (cl - 1);
      u.valid = u.allcall && cl <= 4;
      return u;
    }
    case 0: case 16:
      u.rl = int(bits_value(bits, 8, 1)); u.aq = int(bits_value(bits, 13, 1));
      if (u.uf == 0) u.ds = int(bits_value(bits, 14, 8));
      if (u.uf == 16) {
        u.uds = int(bits_value(bits, 32, 8));
        if (u.uds == 0x32 && u.address == 0xFFFFFFu) u.tcas_addr = int64_t(bits_value(bits, 64, 24));
      }
      break;
    case 4: case 5: case 20: case 21:
      u.pc = int(bits_value(bits, 5, 3)); u.rr = int(bits_value(bits, 8, 5));
      u.di = int(bits_value(bits, 13, 3)); u.sd = int(bits_value(bits, 16, 16));
      if (u.di == 0 || u.di == 1 || u.di == 7) u.ii = u.sd >> 12;
      else if (u.di == 3) u.si = u.sd >> 10;
      break;
    default:
      break;
  }
  u.valid = true;
  return u;
}

}  // namespace d1030
