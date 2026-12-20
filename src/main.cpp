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

using namespace d1030;

namespace {
void usage() {
  std::fprintf(stderr,
               "usage: dump1030 [options] < iq\n"
               "  --rate HZ            sample rate (default 10e6; >= 8e6 needed for 4 Mchip/s DPSK)\n"
               "  --format s16|f32|s8  input samples: interleaved int16 (airspy_rx -t 2), float32 (-t 0), int8 (hackrf)\n"
               "  --input FILE         read FILE instead of stdin\n"
               "  --threshold-db DB    pulse threshold above the median envelope (default 8)\n"
               "  --min-votes N        timing offsets that must agree (default 3)\n"
               "  --all                also report P6 pulses that could not be decoded\n"
               "  --avr                AVR lines @<12 MHz ticks><hex>; instead of JSONL\n"
               "  --start-us T         fixed timebase: t = T + sample/rate (no host clock)\n"
               "  --window-s S         host-clock lower-envelope window (default 10)\n"
               "  --gap-us U           report lost samples above U microseconds (default 1000)\n"
               "  --sync-s S           emit a sync line every S seconds (default 10, 0 = off)\n"
               "  --latency-s S        hold events S seconds so a gap found later still fixes their time\n"
               "                       (default: the gap confirmation time, 3 s; 0 = print at once)\n"
               "  --stats              summary on stderr at exit\n");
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
int64_t now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}
}  // namespace

int main(int argc, char** argv) {
  DetectorConfig dc;
  std::string fmt = "s16", input;
  bool avr = false, stats = false, fixed = false;
  double start_us = 0, window_s = 10, gap_us = 1000, sync_s = 10, latency_s = -1;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> const char* {
      if (i + 1 >= argc) { usage(); std::exit(2); }
      return argv[++i];
    };
    if (a == "--rate") dc.fs = num("--rate", val(), 2e6, 100e6);
    else if (a == "--format") fmt = val();
    else if (a == "--input") input = val();
    else if (a == "--threshold-db") dc.threshold_db = num("--threshold-db", val(), 3, 40);
    else if (a == "--min-votes") dc.min_votes = int(num("--min-votes", val(), 1, 50));
    else if (a == "--all") dc.report_undecoded = true;
    else if (a == "--avr") avr = true;
    else if (a == "--start-us") { fixed = true; start_us = num("--start-us", val(), -1e17, 1e17); }
    else if (a == "--window-s") window_s = num("--window-s", val(), 1, 3600);
    else if (a == "--gap-us") gap_us = num("--gap-us", val(), 10, 1e7);
    else if (a == "--sync-s") sync_s = num("--sync-s", val(), 0, 86400);
    else if (a == "--latency-s") latency_s = num("--latency-s", val(), 0, 60);
    else if (a == "--stats") stats = true;
    else if (a == "-h" || a == "--help") { usage(); return 0; }
    else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(); return 2; }
  }
  size_t bps;
  if (fmt == "s16") bps = 4;
  else if (fmt == "f32") bps = 8;
  else if (fmt == "s8") bps = 2;
  else { std::fprintf(stderr, "dump1030: bad --format '%s' (s16, f32 or s8)\n", fmt.c_str()); return 2; }
  if (dc.fs < 8e6) std::fprintf(stderr, "warning: rate %.0f is below 8 Msps, DPSK chips may not be resolved\n", dc.fs);

  FILE* in = stdin;
  if (!input.empty() && !(in = std::fopen(input.c_str(), "rb"))) { std::perror(input.c_str()); return 1; }
  Timebase tb = fixed ? Timebase(dc.fs, int64_t(std::llround(start_us * 1e3))) : Timebase(dc.fs, window_s, gap_us);
  Detector det(dc);
  std::vector<Event> ev;
  const size_t chunk = size_t(1) << 18;
  std::vector<unsigned char> raw(chunk * bps);
  std::vector<cf> z(chunk);
  uint64_t total = 0, next_sync = 0;
  std::map<int, uint64_t> by_uf;
  uint64_t decoded = 0;
  if (latency_s < 0) latency_s = tb.confirm_s();
  const uint64_t hold = uint64_t(latency_s * dc.fs);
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
    if (!avr) {
      for (const auto& g : tb.take_gaps())
        std::printf("{\"type\":\"gap\",\"sample\":%llu,\"lost_us\":%.0f}\n", (unsigned long long)g.sample, g.lost_us);
      if (!fixed && sync_s > 0 && total >= next_sync) {
        std::printf("{\"type\":\"sync\",\"sample\":%llu,\"host_us\":%s,\"t_us\":%s}\n", (unsigned long long)total,
                    format_ns_as_us(host).c_str(), format_ns_as_us(tb.to_ns(double(total))).c_str());
        next_sync = total + uint64_t(sync_s * dc.fs);
      }
    }
    det.push(z.data(), n, ev);
    emit(ev);
    drain(false);
    std::fflush(stdout);
    if (got == 0) break;
  }
  det.flush(ev);
  emit(ev);
  drain(true);
  if (stats) {
    std::fprintf(stderr, "dump1030: %.1f s of samples, %llu P6 pulses, %llu decoded", double(total) / dc.fs,
                 (unsigned long long)det.pulses_p6(), (unsigned long long)decoded);
    for (const auto& kv : by_uf) std::fprintf(stderr, ", UF%d=%llu", kv.first, (unsigned long long)kv.second);
    std::fprintf(stderr, "\n");
  }
  return 0;
}
