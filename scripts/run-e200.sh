#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
#
# Run dump1030 on an AntSDR E200 (AD9361), or any AD936x board served by iiod
# (ADALM-Pluto, ...), through libiio. Tested with libiio 1.0 and the firmware at
# https://github.com/enricolorenzoni59/antsdr-e200-fw
#
#   scripts/run-e200.sh                              # defaults below, JSONL on stdout
#   URI=ip:192.168.2.1 GAIN=50 scripts/run-e200.sh --stats > uplink.jsonl 2> uplink.header
#
# Settings (environment variables):
#   URI    iio context               (default ip:192.168.1.10)
#   FREQ   RX LO, Hz                 (default 1030000000)
#   RATE   sample rate, Hz           (default 10000000; dump1030 needs >= 8 Msps)
#   BW     RF bandwidth, Hz          (default 8000000)
#   GAIN   manual RX gain in dB, or slow_attack / fast_attack / hybrid for AGC (default 60)
#   PORT   RX port, e.g. A_BALANCED  (default: leave as is)
#   BUF    samples per iio buffer    (default 262144)
#   DUMP   dump1030 binary           (default: build/dump1030 next to this script, else PATH)
# Any argument is passed on to dump1030.
set -euo pipefail

# rate, sample format and input come from the board: refuse overrides before touching it
for a in "$@"; do
  case $a in
    --rate|--rate=*|--format|--format=*|--input|--input=*)
      echo "run-e200: $a is set by this script (use RATE=...; the board always sends s16)" >&2; exit 2 ;;
  esac
done

URI=${URI:-ip:192.168.1.10}
FREQ=${FREQ:-1030000000}
RATE=${RATE:-10000000}
BW=${BW:-8000000}
GAIN=${GAIN:-60}
PORT=${PORT:-}
BUF=${BUF:-262144}
here=$(cd "$(dirname "$0")" && pwd)
DUMP=${DUMP:-}
if [[ -z $DUMP ]]; then
  if [[ -x $here/../build/dump1030 ]]; then DUMP=$here/../build/dump1030; else DUMP=$(command -v dump1030 || true); fi
fi
die() { echo "run-e200: $*" >&2; exit 1; }
[[ -n $DUMP && -x $DUMP ]] || die "dump1030 not found: build it (cmake --build build) or set DUMP=/path/to/dump1030"
command -v iio_attr >/dev/null || die "iio_attr not found: install libiio (>= 1.0 recommended)"

# libiio 1.0 has iio_rwdev; 0.x has iio_readdev with the same arguments
if command -v iio_rwdev >/dev/null; then READ=iio_rwdev
elif command -v iio_readdev >/dev/null; then READ=iio_readdev
else die "neither iio_rwdev (libiio 1.0) nor iio_readdev (libiio 0.x) found"; fi

attr() { iio_attr -u "$URI" "$@"; }
phy_in() { attr -i -c ad9361-phy voltage0 "$@"; }

attr -C uri >/dev/null 2>&1 || die "no iio context at $URI (is the board on, iiod running, URI right?)"

attr -c ad9361-phy altvoltage0 frequency "$FREQ" >/dev/null       # altvoltage0 = RX LO
phy_in sampling_frequency "$RATE" >/dev/null
phy_in rf_bandwidth "$BW" >/dev/null
case $GAIN in
  slow_attack|fast_attack|hybrid) phy_in gain_control_mode "$GAIN" >/dev/null ;;
  *) phy_in gain_control_mode manual >/dev/null; phy_in hardwaregain "$GAIN" >/dev/null ;;
esac
[[ -n $PORT ]] && phy_in rf_port_select "$PORT" >/dev/null

# read back what the board actually applied, for the dump1030 header
lo=$(attr -c ad9361-phy altvoltage0 frequency)
fs=$(phy_in sampling_frequency)
bw=$(phy_in rf_bandwidth)
gm=$(phy_in gain_control_mode)
g=$(phy_in hardwaregain)
port=$(phy_in rf_port_select)
kernel=$(attr -C local,kernel 2>/dev/null | sed "s/^[^:]*: //" || echo unknown)
libiio=$(iio_attr -V 2>/dev/null | sed -n 's/^Libiio version: \([^ ]*\).*/libiio \1/p' || true)
[[ $fs == "$RATE" ]] || echo "run-e200: warning: board runs at $fs Hz, not $RATE" >&2

note="AD936x via libiio: uri $URI, LO $lo Hz, fs $fs Hz, rf_bw $bw Hz, gain $gm $g, port $port, buffer $BUF, board kernel $kernel, $READ, ${libiio:-libiio ?}"
echo "run-e200: $note" >&2

# 12-bit samples arrive sign-extended in int16 I/Q pairs: dump1030 --format s16
"$READ" -u "$URI" -b "$BUF" cf-ad9361-lpc voltage0 voltage1 |
  "$DUMP" --rate "$fs" --format s16 --note "$note" "$@"
