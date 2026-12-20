# dump1030

Decoder for Mode S **interrogations** (uplink, 1030 MHz) from raw IQ samples.
It reads IQ on stdin and writes one JSON object per line (or AVR with `--avr`).

```sh
airspy_rx -f 1030 -a 10000000 -t 2 -r /dev/stdout | dump1030 > uplink.jsonl
```

There are no dependencies beyond a C++17 compiler and CMake.

## Quickstart

```sh
git clone https://github.com/enricolorenzoni59/dump1030 && cd dump1030
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
ctest --test-dir build                      # all tests should pass

# synthetic check, no radio needed
build/iqgen --duration-us 300 --noise 20 --event t_us=50,uf=11,pr=1,si=35 | build/dump1030 --start-us 0
```

### Airspy R2 / Mini (airspy_rx)

```sh
airspy_rx -f 1030 -a 10000000 -t 2 -g 16 -r /dev/stdout | build/dump1030 > uplink.jsonl
```

`-t 2` gives int16 IQ. Choose the receiver with `-s <serial>`.

### AntSDR E200 (and other AD936x boards: ADALM-Pluto, …)

`scripts/run-e200.sh` configures the AD9361 over libiio: RX LO 1030 MHz, 10 Msps, 8 MHz RF bandwidth, manual gain 60 dB. It reads back what the board applied, writes that into the dump1030 header via `--note`, and streams the samples into dump1030:

```sh
scripts/run-e200.sh --stats > uplink.jsonl 2> uplink.header
URI=ip:192.168.2.1 GAIN=50 scripts/run-e200.sh      # other board or gain; GAIN=slow_attack for AGC
```

The settings are environment variables: `URI FREQ RATE BW GAIN PORT BUF DUMP`, documented at the top of the script. Any argument is passed on to dump1030. The script works with libiio 1.0 (`iio_rwdev`) and falls back to 0.x (`iio_readdev`). The E200 runs the firmware at [enricolorenzoni59/antsdr-e200-fw](https://github.com/enricolorenzoni59/antsdr-e200-fw).

The same steps by hand, with libiio 1.0:

```sh
U=ip:192.168.1.10          # or ip:pluto.local, usb:
iio_attr -u $U -c ad9361-phy altvoltage0 frequency 1030000000          # RX LO
iio_attr -u $U -i -c ad9361-phy voltage0 sampling_frequency 10000000
iio_attr -u $U -i -c ad9361-phy voltage0 rf_bandwidth 8000000
iio_attr -u $U -i -c ad9361-phy voltage0 gain_control_mode manual
iio_attr -u $U -i -c ad9361-phy voltage0 hardwaregain 60
iio_rwdev -u $U -b 262144 cf-ad9361-lpc voltage0 voltage1 | build/dump1030 --rate 10e6 > uplink.jsonl
```

The AD9361 delivers 12-bit samples in int16, so the default `--format s16` is correct. Over Ethernet, 10 Msps (40 MB/s) can exceed what iiod sustains, so watch for `gap` lines. In libiio 1.0, `iio_rwdev` replaces `iio_readdev`.

## What it decodes

- P1/P2/P6 detection. DPSK demodulation at 4 Mchip/s, with CFO estimation and voting over several timing offsets.
- UF0, 4, 5, 11, 16, 20, 21 and 24.
  - The address comes from the Address/Parity field: AP = CRC xor ap(addr). It is recovered by inverting ap() over GF(2).
  - UF11 all-calls: PR, II or SI from IC/CL.
  - UF4/5/20/21: PC, RR, DI, SD, and IIS or SIS. This tells you which radar is talking to which aircraft.
  - UF0/16: RL, AQ and DS. TCAS broadcasts (UF16 to FFFFFF, UDS 0x32) also give the sender's address.
- Timestamps in µs. With a live stream, a lower-envelope host-clock timebase is used: the minimum of (host time − sample time) over a window. Lost USB samples are reported as `gap` lines. With `--start-us` the timebase is fixed: t = start + n/fs.

## Output

```json
{"type":"uplink","t_us":1797789123456789.250,"sample":123456789,"fmt":"P6","bits":56,"uf":11,
 "hex":"589B000005DD7C","addr":"FFFFFF","addr_verified":true,"allcall":true,"snr_db":18.6,"width_us":16.30,
 "cfo_hz":-1840,"conf":0.973,"votes":8,"p1_db":-0.4,"p2_db":-0.4,"pr":1,"si":35}
{"type":"gap","sample":200000000,"lost_us":2048}
{"type":"sync","sample":300000000,"host_us":...,"t_us":...}
```

- `t_us` is the leading edge of P6, in µs since the epoch.
- `p1_db` and `p2_db` give the P1/P2 level relative to P6.
- `addr`: for UF11, the parity is checked against the all-call address and `addr_verified` is true. For every other format the address is only *recovered* from AP = CRC xor ap(addr): a bit error yields a different, plausible-looking address, and `addr_verified` is false. Cross-check with a 1090 MHz receiver, or with repetition, before trusting it.
- Events are held for `--latency-s` (default 3 s), so that a sample gap found later still corrects their time. Use `--latency-s 0` to print them at once.
- `gap` lines give the first sample after the loss. With typical USB jitter, the location is accurate to the run of late reads, a few tens of ms.
- `--all` also prints P6 pulses that could not be decoded (`"decoded":false`).

## Generating test signals

`iqgen` synthesises interrogations as int16 IQ, so tests need no large captures:

```sh
iqgen --rate 10e6 --duration-us 400 --noise 20 \
      --event t_us=50,uf=11,pr=1,si=35 \
      --event t_us=150,uf=4,addr=4D2258,di=3,sis=35 | dump1030 --start-us 0
```

Event keys are `t_us uf addr pr ii si pc rr di iis sis rl aq ds ma amp phase p5 nopreamble`.

## Build and test

```sh
cmake -S . -B build && cmake --build build -j && ctest --test-dir build --output-on-failure
```

The tests are written test-first, with a tiny built-in harness and no external framework. They cover:
- CRC and AP;
- field roundtrips;
- demodulation over sample rate, fractional offset and CFO;
- known timing slips;
- determinism under any chunking;
- the timebase with simulated USB jitter and dropped samples;
- the exact JSON and AVR output.

## Self-describing runs

At start, dump1030 writes a header to stderr. stdout carries only JSONL (or AVR).

```
# dump1030 0.1.0 (commit 1a2b3c4d5e6f, 2026-12-20T23:37:51+01:00)
# author: Enrico Lorenzoni, license GPL-3.0-or-later
# build: Release, gcc 12.2.0, Linux aarch64
# started: 2026-12-20T22:40:00Z (host clock 1797806400123456.789 us)
# command: dump1030 --note 'airspy_rx -g 16, R2 unfiltered, 1090 antenna'
# input: stdin, format s16, rate 10000000 Hz
# detector: threshold_db 8, min_votes 3, report_undecoded no
# timebase: host clock (system_clock), window_s 10, gap_us 1000, latency_s 3
# output: JSONL, sync every 10 s
# note: airspy_rx -g 16, R2 unfiltered, 1090 antenna
```

dump1030 cannot see the receiver settings, so put them in `--note`. Keep the header with a shared capture: `dump1030 ... > uplink.jsonl 2> uplink.header`. `--quiet` suppresses the header, and `--version` prints the version and commit.

## Notes

- The default `--threshold-db` is 8 dB above the median envelope. On a real capture, 12 dB lost about half the decodable interrogations, which were only 10–17 dB above the noise.
- Mode A/C and intermode all-call interrogations (P1–P3[–P4]) are not decoded yet.

- Use at least 8 Msps; 10 Msps is recommended. The chips are 0.25 µs long.
- On a Raspberry Pi, decoding 10 Msps takes about 30 % of one core.

## Real-signal regression tests

The public tests use only synthetic IQ. Real captures live in [dump1030-captures](https://github.com/enricolorenzoni59/dump1030-captures):
- 1030 MHz off the air in northern Italy;
- an AntSDR E200 TX→RX loopback.

```sh
git clone https://github.com/enricolorenzoni59/dump1030-captures
dump1030-captures/validate.py --dump build/dump1030
```

## Acknowledgements

Thanks to [MicroPhase / AntSDR](https://github.com/MicroPhase/antsdr_uhd) for providing a beautiful AntSDR E200, and to [Airspy](https://airspy.com/) for the Airspy R2. All real-signal development and validation of dump1030 was done on these two receivers.

## License

Copyright (C) 2026 Enrico Lorenzoni.

dump1030 is free software. You can redistribute and/or modify it under the terms of the GNU General Public License, as published by the Free Software Foundation, either version 3 of the License or (at your option) any later version. See [LICENSE](LICENSE).

If you need terms other than the GPL, for example to embed dump1030 in a closed-source product, contact the author.
