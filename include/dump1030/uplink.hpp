// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Mode S uplink formats (UF0/4/5/11/16/20/21/24): build and parse.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace d1030 {

struct UplinkSpec {             // used by the generator and the tests
  int uf = 11;
  uint32_t address = 0xFFFFFF;  // ignored for UF11 (all-call uses FFFFFF)
  int pr = 0, ii = -1, si = -1; // UF11: interrogator code, II or SI
  int pc = 0, rr = 0, di = 7, iis = 0, sis = 0, sd_rest = 0;  // UF4/5/20/21
  int rl = 0, aq = 0, ds = 0;   // UF0/16
  std::vector<uint8_t> ma;      // UF20/21 MA, UF16 MU, UF24 MC: bytes, zero padded
};

std::vector<uint8_t> build_uplink(const UplinkSpec& s);

struct Uplink {
  bool valid = false;    // known UF, length consistent; for UF11 parity checks against FFFFFF
  int uf = -1;
  int nbits = 0;
  uint32_t ap = 0, overlay = 0, address = 0;
  bool allcall = false;
  bool addr_verified = false;  // true only when parity was checked against a known address (UF11 all-call)
  int pr = -1, ii = -1, si = -1;   // interrogator identity (UF11 IC/CL, or IIS / SIS of UF4/5/20/21)
  int pc = -1, rr = -1, di = -1, sd = -1;
  int rl = -1, aq = -1, ds = -1;
  int uds = -1;               // UF16: first MU byte (0x32 = TCAS broadcast / resolution message)
  int64_t tcas_addr = -1;     // UF16 sent to FFFFFF with UDS 0x32: address of the transmitting TCAS
};

Uplink parse_uplink(const uint8_t* bits, size_t nbits);
int uplink_length(int uf);  // 56, 112 or 0 if unknown
bool bits_equal(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b);

}  // namespace d1030
