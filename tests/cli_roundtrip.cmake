# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# iqgen | dump1030 end-to-end: three interrogations in, three JSON lines out.
execute_process(
  COMMAND ${IQGEN} --rate 10e6 --duration-us 400 --noise 20 --seed 2
          --event t_us=50,uf=11,pr=1,si=35
          --event t_us=150,uf=4,addr=4D2258,di=3,sis=35
          --event t_us=250,uf=20,addr=710102,di=1,iis=2
  COMMAND ${DUMP} --rate 10e6 --start-us 0
  OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "pipeline failed: ${rc}")
endif()
string(REGEX MATCHALL "\"type\":\"uplink\"" lines "${out}")
list(LENGTH lines n)
if(NOT n EQUAL 3)
  message(FATAL_ERROR "expected 3 uplinks, got ${n}:\n${out}")
endif()
foreach(want "\"si\":35" "\"addr\":\"4D2258\"" "\"addr\":\"710102\"" "\"t_us\":53.")
  string(FIND "${out}" "${want}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "missing ${want} in:\n${out}")
  endif()
endforeach()
