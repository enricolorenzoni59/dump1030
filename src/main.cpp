// dump1030: decode Mode S interrogations (1030 MHz) from raw IQ on stdin.
//   airspy_rx -f 1030 -a 10000000 -t 2 -r /dev/stdout | dump1030 > uplink.jsonl
#include <chrono>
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
               "  --threshold-db DB    pulse threshold above the median envelope (default 12)\n"
               "  --min-votes N        timing offsets that must agree (default 3)\n"
               "  --all                also report P6 pulses that could not be decoded\n"
               "  --avr                AVR lines @<12 MHz ticks><hex>; instead of JSONL\n"
               "  --start-us T         fixed timebase: t = T + sample/rate (no host clock)\n"
               "  --window-s S         host-clock lower-envelope window (default 10)\n"
               "  --gap-us U           report lost samples above U microseconds (default 1000)\n"
               "  --sync-s S           emit a sync line every S seconds (default 10, 0 = off)\n"
               "  --stats              summary on stderr at exit\n");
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
  double start_us = 0, window_s = 10, gap_us = 1000, sync_s = 10;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> const char* {
      if (i + 1 >= argc) { usage(); std::exit(2); }
      return argv[++i];
    };
    if (a == "--rate") dc.fs = std::atof(val());
    else if (a == "--format") fmt = val();
    else if (a == "--input") input = val();
    else if (a == "--threshold-db") dc.threshold_db = std::atof(val());
    else if (a == "--min-votes") dc.min_votes = std::atoi(val());
    else if (a == "--all") dc.report_undecoded = true;
    else if (a == "--avr") avr = true;
    else if (a == "--start-us") { fixed = true; start_us = std::atof(val()); }
    else if (a == "--window-s") window_s = std::atof(val());
    else if (a == "--gap-us") gap_us = std::atof(val());
    else if (a == "--sync-s") sync_s = std::atof(val());
    else if (a == "--stats") stats = true;
    else if (a == "-h" || a == "--help") { usage(); return 0; }
    else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(); return 2; }
  }
  size_t bps;
  if (fmt == "s16") bps = 4;
  else if (fmt == "f32") bps = 8;
  else if (fmt == "s8") bps = 2;
  else { std::fprintf(stderr, "bad --format\n"); return 2; }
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
  auto emit = [&](std::vector<Event>& v) {
    for (const auto& e : v) {
      if (avr) { if (e.decoded) std::printf("%s\n", format_avr(e, dc.fs).c_str()); }
      else std::printf("%s\n", format_json(e, tb.to_ns(e.p6_start)).c_str());
      if (e.decoded) { ++decoded; ++by_uf[e.msg.uf]; }
    }
    v.clear();
  };
  size_t have = 0;
  for (;;) {
    size_t got = std::fread(raw.data() + have, 1, raw.size() - have, in);
    if (got == 0 && have < bps) break;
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
    std::fflush(stdout);
    if (got == 0) break;
  }
  det.flush(ev);
  emit(ev);
  if (stats) {
    std::fprintf(stderr, "dump1030: %.1f s of samples, %llu P6 pulses, %llu decoded", double(total) / dc.fs,
                 (unsigned long long)det.pulses_p6(), (unsigned long long)decoded);
    for (const auto& kv : by_uf) std::fprintf(stderr, ", UF%d=%llu", kv.first, (unsigned long long)kv.second);
    std::fprintf(stderr, "\n");
  }
  return 0;
}
