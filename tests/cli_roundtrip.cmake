# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# iqgen | dump1030 end-to-end: three interrogations in, three JSON lines out, each checked on its own.
execute_process(
  COMMAND ${IQGEN} --rate 10e6 --duration-us 400 --noise 20 --seed 2
          --event t_us=50,uf=11,pr=1,si=35
          --event t_us=150,uf=4,addr=4D2258,di=3,sis=35
          --event t_us=250,uf=20,addr=710102,di=1,iis=2
  COMMAND ${DUMP} --rate 10e6 --start-us 1797789123456789.001 --quiet
  OUTPUT_VARIABLE out RESULTS_VARIABLE rcs)
foreach(rc IN LISTS rcs)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "pipeline failed: ${rcs}")
  endif()
endforeach()
string(REGEX REPLACE "\n$" "" out "${out}")
string(REPLACE "\n" ";" lines "${out}")
list(LENGTH lines n)
if(NOT n EQUAL 3)
  message(FATAL_ERROR "expected 3 lines, got ${n}:\n${out}")
endif()
# expected: uf, addr, extra field name, extra value, t_us (start + P6 edge; P1 at t_us, P6 3.5 us later)
set(want0 "11;FFFFFF;si;35;1797789123456842")
set(want1 "4;4D2258;si;35;1797789123456942")
set(want2 "20;710102;ii;2;1797789123457042")
foreach(i RANGE 2)
  list(GET lines ${i} l)
  string(JSON type ERROR_VARIABLE jerr GET "${l}" type)
  if(jerr)
    message(FATAL_ERROR "line ${i} is not JSON (${jerr}): ${l}")
  endif()
  string(JSON uf GET "${l}" uf)
  string(JSON addr GET "${l}" addr)
  string(JSON t GET "${l}" t_us)
  set(w "${want${i}}")
  list(GET w 0 wuf)
  list(GET w 1 waddr)
  list(GET w 2 wkey)
  list(GET w 3 wval)
  list(GET w 4 wt)
  string(JSON v GET "${l}" ${wkey})
  if(NOT type STREQUAL "uplink" OR NOT uf EQUAL wuf OR NOT addr STREQUAL waddr OR NOT v EQUAL wval)
    message(FATAL_ERROR "line ${i} wrong: ${l}")
  endif()
  # the fractional start (.001) must survive: P6 edge = start + 53.488 us (+-50 ns), in decimal
  if(NOT l MATCHES "\"t_us\":${wt}\\.(4[4-9]|5[0-3])[0-9],")
    message(FATAL_ERROR "line ${i} time wrong (want ${wt}.488 +- 0.05): ${l}")
  endif()
endforeach()
