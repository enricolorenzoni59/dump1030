// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// Minimal test harness: no external dependencies.
#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace t {
struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); } };
}  // namespace t

#define T_CAT2(a, b) a##b
#define T_CAT(a, b) T_CAT2(a, b)
#define TEST(name)                                              \
  static void name();                                           \
  static t::Reg T_CAT(reg_, name)(#name, name);                 \
  static void name()

#define CHECK(cond)                                                             \
  do {                                                                          \
    if (!(cond)) {                                                              \
      std::fprintf(stderr, "  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
      ++t::failures();                                                          \
    }                                                                           \
  } while (0)

#define CHECK_EQ(a, b)                                                          \
  do {                                                                          \
    auto va_ = (a); auto vb_ = (b);                                             \
    if (!(va_ == vb_)) {                                                        \
      std::fprintf(stderr, "  %s:%d: CHECK_EQ(%s, %s) failed: %s vs %s\n", __FILE__, __LINE__, #a, #b, \
                   std::to_string(va_).c_str(), std::to_string(vb_).c_str());   \
      ++t::failures();                                                          \
    }                                                                           \
  } while (0)

#define CHECK_STR(a, b)                                                         \
  do {                                                                          \
    std::string va_ = (a), vb_ = (b);                                           \
    if (va_ != vb_) {                                                           \
      std::fprintf(stderr, "  %s:%d: CHECK_STR failed:\n    got:  %s\n    want: %s\n", __FILE__, __LINE__, \
                   va_.c_str(), vb_.c_str());                                   \
      ++t::failures();                                                          \
    }                                                                           \
  } while (0)

#define CHECK_NEAR(a, b, tol)                                                   \
  do {                                                                          \
    double va_ = (a), vb_ = (b);                                                \
    if (!(std::fabs(va_ - vb_) <= (tol))) {                                     \
      std::fprintf(stderr, "  %s:%d: CHECK_NEAR(%s, %s, %s) failed: %g vs %g\n", __FILE__, __LINE__, #a, #b, \
                   #tol, va_, vb_);                                             \
      ++t::failures();                                                          \
    }                                                                           \
  } while (0)
