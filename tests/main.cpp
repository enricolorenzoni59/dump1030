// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
#include "test.hpp"
#include <cstring>

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int ran = 0, failed_cases = 0;
  for (auto& c : t::registry()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    int before = t::failures();
    c.fn();
    ++ran;
    bool ok = t::failures() == before;
    if (!ok) ++failed_cases;
    std::printf("[%s] %s\n", ok ? " OK " : "FAIL", c.name);
  }
  std::printf("%d tests, %d failed\n", ran, failed_cases);
  return failed_cases ? 1 : 0;
}
