// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#pragma once
#include <cstdint>
#include <string>

#include "dump1030/detector.hpp"

namespace d1030 {

std::string format_json(const Event& e, int64_t t_ns);
// AVR-style line with a 12 MHz timestamp derived from the sample counter: @TTTTTTTTTTTT<hex>;
std::string format_avr(const Event& e, double fs);
std::string format_ns_as_us(int64_t t_ns);
// Parse a decimal time in microseconds ("-12", "1797789123456789.125") into nanoseconds,
// exactly (no floating point). At most 3 decimals, |value| <= 4e15 us. False if invalid.
bool parse_us_to_ns(const char* s, int64_t& ns);

}  // namespace d1030
