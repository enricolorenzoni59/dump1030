// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Enrico Lorenzoni
// dump1030: decode Mode S interrogations (1030 MHz) from raw IQ on stdin.
//   airspy_rx -f 1030 -a 10000000 -t 2 -r /dev/stdout | dump1030 > uplink.jsonl
#include <cerrno>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "dump1030/detector.hpp"
#include "dump1030/output.hpp"
#include "dump1030/timebase.hpp"
#include "dump1030_version.hpp"

#include <ctime>
#include <sys/utsname.h>

using namespace d1030;

namespace {
constexpr const char* kAuthor = "Enrico Lorenzoni";

std::string version_line() {
  const std::string tag = DUMP1030_GIT_TAG;
  return std::string("dump1030 ") + DUMP1030_VERSION + (tag.empty() ? "" : " [" + tag + "]") + " (commit " +
         DUMP1030_GIT_COMMIT + ", " + DUMP1030_GIT_DATE + ")";
}

void usage(FILE* f) {
  std::fprintf(f, "%s\nby %s\nMode S interrogation (1030 MHz) decoder: raw IQ in, JSONL out.\n"
                  "License GPL-3.0-or-later: free software, no warranty. See LICENSE.\n\n", version_line().c_str(), kAuthor);
  std::fprintf(f,
               "usage: dump1030 [options] < iq\n"
               "  --rate HZ            sample rate (default 10e6; >= 8e6 needed for 4 Mchip/s DPSK)\n"
               "  --format s16|f32|s8  input samples: interleaved int16 (airspy_rx -t 2), float32 (-t 0), int8 (hackrf)\n"
               "  --input FILE         read FILE instead of stdin\n"
               "  --threshold-db DB    pulse threshold above the median envelope (default 8)\n"
               "  --min-votes N        timing offsets that must agree (default 3)\n"
               "  --all                also report P6 pulses that could not be decoded\n"
               "  --avr                AVR lines @<12 MHz ticks><hex>; instead of JSONL\n"
               "  --start-us T         fixed timebase: t = T + sample/rate (no host clock); T in us, exact to 1 ns\n"
               "  --window-s S         host-clock lower-envelope window (default 10)\n"
               "  --gap-us U           report lost samples above U microseconds (default 1000)\n"
               "  --sync-s S           emit a sync line every S seconds (default 10, 0 = off)\n"
               "  --latency-s S        hold events S seconds so a gap found later still fixes their time\n"
               "                       (default: the gap confirmation time, 3 s; 0 = print at once)\n"
               "  --stats              summary on stderr at exit\n"
               "  --note TEXT          free text copied into the header (receiver, gain, antenna, command...)\n"
               "  --quiet              no header on stderr\n"
               "  --version            print version and commit\n"
               "  -h, --help           this help\n"
               "\nAt start a header on stderr records version, commit, build, command line and every\n"
               "effective parameter, so a shared capture can be reproduced. stdout carries only JSONL.\n");
}
// Strict number parsing: the whole argument must be a finite number inside [lo, hi].
double num(const char* opt, const char* v, double lo, double hi) {
  char* end = nullptr;
  errno = 0;
  const double x = std::strtod(v, &end);
  if (errno || end == v || *end != '\0' || !std::isfinite(x) || x < lo || x > hi) {
    std::fprintf(stderr, "dump1030: invalid value '%s' for %s (expected %g..%g)\n", v, opt, lo, hi);
    std::exit(2);
  }
  return x;
}
int inum(const char* opt, const char* v, int lo, int hi) {
  char* end = nullptr;
  errno = 0;
  const long x = std::strtol(v, &end, 10);
  if (errno || end == v || *end != '\0' || x < lo || x > hi) {
    std::fprintf(stderr, "dump1030: invalid value '%s' for %s (expected an integer %d..%d)\n", v, opt, lo, hi);
    std::exit(2);
  }
  return int(x);
}
// stdout carries the capture: any write error must end the run with a failure, never silently.
void check_stdout() {
  if (std::fflush(stdout) != 0 || std::ferror(stdout)) {
    std::fprintf(stderr, "dump1030: write error on stdout: %s\n", std::strerror(errno));
    std::exit(1);
  }
}
int64_t now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}
}  // namespace

int main(int argc, char** argv) {
  DetectorConfig dc;
  std::string fmt = "s16", input;
  bool avr = false, stats = false, fixed = false, quiet = false;
  std::string note;
  int64_t start_ns = 0;
  std::string start_arg;
  double window_s = 10, gap_us = 1000, sync_s = 10, latency_s = -1;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> const char* {
      if (i + 1 >= argc) { usage(stderr); std::exit(2); }
      return argv[++i];
    };
    if (a == "--rate") dc.fs = num("--rate", val(), 2e6, 100e6);
    else if (a == "--format") fmt = val();
    else if (a == "--input") input = val();
    else if (a == "--threshold-db") dc.threshold_db = num("--threshold-db", val(), 3, 40);
    else if (a == "--min-votes") dc.min_votes = inum("--min-votes", val(), 1, 50);
    else if (a == "--all") dc.report_undecoded = true;
    else if (a == "--avr") avr = true;
    else if (a == "--start-us") {
      fixed = true;
      start_arg = val();
      if (!parse_us_to_ns(start_arg.c_str(), start_ns)) {
        std::fprintf(stderr, "dump1030: invalid value '%s' for --start-us (decimal us, at most 3 decimals, |t| <= 4e15)\n", start_arg.c_str());
        return 2;
      }
    }
    else if (a == "--window-s") window_s = num("--window-s", val(), 1, 3600);
    else if (a == "--gap-us") gap_us = num("--gap-us", val(), 10, 1e7);
    else if (a == "--sync-s") sync_s = num("--sync-s", val(), 0, 86400);
    else if (a == "--latency-s") latency_s = num("--latency-s", val(), 0, 60);
    else if (a == "--stats") stats = true;
    else if (a == "-h" || a == "--help") { usage(stdout); return 0; }
    else if (a == "--version") { std::printf("%s\n", version_line().c_str()); return 0; }
    else if (a == "--note") note = val();
    else if (a == "--quiet") quiet = true;
    else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(stderr); return 2; }
  }
  size_t bps;
  if (fmt == "s16") bps = 4;
  else if (fmt == "f32") bps = 8;
  else if (fmt == "s8") bps = 2;
  else { std::fprintf(stderr, "dump1030: bad --format '%s' (s16, f32 or s8)\n", fmt.c_str()); return 2; }
  if (dc.fs < 8e6) std::fprintf(stderr, "warning: rate %.0f is below 8 Msps, DPSK chips may not be resolved\n", dc.fs);

  if (latency_s < 0) latency_s = fixed ? 0.0 : 3.0;
  if (!quiet) {
    auto q = [](const std::string& a) {
      if (a.find_first_of(" \t'\"$\\") == std::string::npos && !a.empty()) return a;
      std::string r = "'";
      for (char ch : a) r += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
      return r + "'";
    };
    std::string cmd;
    for (int i = 0; i < argc; ++i) cmd += (i ? " " : "") + q(argv[i]);
    const std::time_t now = std::time(nullptr);
    char ts[32];
    std::strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
    struct utsname un{};
    uname(&un);
    std::string compiler =
#if defined(__clang__)
        std::string("clang ") + __clang_version__;
#elif defined(__GNUC__)
        std::string("gcc ") + __VERSION__;
#else
        "unknown";
#endif
    FILE* e = stderr;
    std::fprintf(e, "# %s\n", version_line().c_str());
    std::fprintf(e, "# author: %s, license GPL-3.0-or-later\n", kAuthor);
    std::fprintf(e, "# build: %s, %s, %s %s\n", DUMP1030_BUILD_TYPE, compiler.c_str(), un.sysname, un.machine);
    std::fprintf(e, "# started: %s (host clock %s us)\n", ts, format_ns_as_us(now_ns()).c_str());
    std::fprintf(e, "# command: %s\n", cmd.c_str());
    std::fprintf(e, "# input: %s, format %s, rate %.0f Hz\n", input.empty() ? "stdin" : input.c_str(), fmt.c_str(), dc.fs);
    std::fprintf(e, "# detector: threshold_db %g, min_votes %d, report_undecoded %s\n", dc.threshold_db, dc.min_votes,
                 dc.report_undecoded ? "yes" : "no");
    if (fixed) std::fprintf(e, "# timebase: fixed, start_us %s\n", format_ns_as_us(start_ns).c_str());
    else std::fprintf(e, "# timebase: host clock (system_clock), window_s %g, gap_us %g, latency_s %g\n", window_s, gap_us, latency_s);
    if (avr || fixed || sync_s <= 0) std::fprintf(e, "# output: %s\n", avr ? "AVR" : "JSONL");
    else std::fprintf(e, "# output: JSONL, sync every %g s\n", sync_s);
    if (!note.empty()) std::fprintf(e, "# note: %s\n", note.c_str());
    std::fflush(e);
  }
  FILE* in = stdin;
  if (!input.empty() && !(in = std::fopen(input.c_str(), "rb"))) { std::perror(input.c_str()); return 1; }
  Timebase tb = fixed ? Timebase(dc.fs, start_ns) : Timebase(dc.fs, window_s, gap_us);
  Detector det(dc);
  std::vector<Event> ev;
  const size_t chunk = size_t(1) << 18;
  std::vector<unsigned char> raw(chunk * bps);
  std::vector<cf> z(chunk);
  uint64_t total = 0, next_sync = 0;
  std::map<int, uint64_t> by_uf;
  uint64_t decoded = 0;
  // Hold events long enough for a gap to be confirmed (confirm_s plus up to two reads) before
  // their time is fixed; --latency-s can only lengthen it, or set 0 to print at once.
  const uint64_t confirm_hold = fixed ? 0 : uint64_t(tb.confirm_s() * dc.fs) + 2 * chunk;
  const uint64_t hold = latency_s == 0 ? 0 : std::max(uint64_t(latency_s * dc.fs), confirm_hold);
  std::deque<Event> pending;
  auto print = [&](const Event& e) {
    if (avr) { if (e.decoded) std::printf("%s\n", format_avr(e, dc.fs).c_str()); }
    else std::printf("%s\n", format_json(e, tb.to_ns(e.p6_start)).c_str());
  };
  auto drain = [&](bool all) {
    while (!pending.empty() && (all || pending.front().sample + hold <= total)) {
      print(pending.front());
      pending.pop_front();
    }
  };
  auto emit = [&](std::vector<Event>& v) {
    for (auto& e : v) {
      if (e.decoded) { ++decoded; ++by_uf[e.msg.uf]; }
      pending.push_back(std::move(e));
    }
    v.clear();
  };
  size_t have = 0;
  for (;;) {
    size_t got = std::fread(raw.data() + have, 1, raw.size() - have, in);
    if (got == 0 && std::ferror(in)) {
      std::fprintf(stderr, "dump1030: read error: %s\n", std::strerror(errno));
      return 1;
    }
    if (got == 0 && have < bps) {
      if (have) std::fprintf(stderr, "dump1030: %zu trailing bytes ignored (incomplete sample)\n", have);
      break;
    }
    have += got;
    const size_t n = have / bps;
    if (n == 0) { if (got == 0) break; continue; }
    const int64_t host = now_ns();
    for (size_t i = 0; i < n; ++i) {
      const unsigned char* p = raw.data() + i * bps;
      if (bps == 4) { int16_t r, q; std::memcpy(&r, p, 2); std::memcpy(&q, p + 2, 2); z[i] = cf(r, q); }
      else if (bps == 8) { float r, q; std::memcpy(&r, p, 4); std::memcpy(&q, p + 4, 4); z[i] = cf(r, q); }
      else z[i] = cf(float(int8_t(p[0])), float(int8_t(p[1])));
    }
    std::memmove(raw.data(), raw.data() + n * bps, have - n * bps);
    have -= n * bps;
    total += n;
    tb.observe(total, host);
    {
      auto gaps = tb.take_gaps();  // taken in every mode, so they never pile up
      if (!avr)
        for (const auto& g : gaps)
          std::printf("{\"type\":\"gap\",\"sample\":%llu,\"lost_us\":%.0f}\n", (unsigned long long)g.sample, g.lost_us);
    }
    if (!avr) {
      if (!fixed && sync_s > 0 && total >= next_sync) {
        std::printf("{\"type\":\"sync\",\"sample\":%llu,\"host_us\":%s,\"t_us\":%s}\n", (unsigned long long)total,
                    format_ns_as_us(host).c_str(), format_ns_as_us(tb.to_ns(double(total))).c_str());
        next_sync = total + uint64_t(sync_s * dc.fs);
      }
    }
    det.push(z.data(), n, ev);
    emit(ev);
    drain(false);
    // offsets of stretches before the oldest event still waiting are no longer needed
    tb.forget_before(pending.empty() ? (total > hold ? total - hold : 0) : pending.front().sample);
    check_stdout();
    if (got == 0) break;
  }
  det.flush(ev);
  emit(ev);
  drain(true);
  check_stdout();
  if (det.bad_samples())
    std::fprintf(stderr, "dump1030: warning: %llu non-finite or absurd input samples were zeroed\n",
                 (unsigned long long)det.bad_samples());
  if (stats && !quiet) {
    std::fprintf(stderr, "dump1030: %.1f s of samples, %llu P6 pulses, %llu decoded", double(total) / dc.fs,
                 (unsigned long long)det.pulses_p6(), (unsigned long long)decoded);
    for (const auto& kv : by_uf) std::fprintf(stderr, ", UF%d=%llu", kv.first, (unsigned long long)kv.second);
    std::fprintf(stderr, "\n");
  }
  return 0;
}
