# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# -h / --version identify author and commit; a run documents itself on stderr and keeps stdout pure JSONL.
execute_process(COMMAND ${DUMP} -h OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "-h exit ${rc}")
endif()
foreach(want "Enrico Lorenzoni" "commit" "--note")
  string(FIND "${out}${err}" "${want}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "-h lacks '${want}':\n${out}${err}")
  endif()
endforeach()
# the commit is always a plain hash (a tag description, if any, is shown separately)
if(NOT "${out}${err}" MATCHES "commit ([0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]|unknown)")
  message(FATAL_ERROR "-h has no commit id:\n${out}${err}")
endif()

execute_process(COMMAND ${DUMP} --version OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT out MATCHES "^dump1030 ")
  message(FATAL_ERROR "--version: rc ${rc} '${out}'")
endif()

execute_process(
  COMMAND ${IQGEN} --duration-us 400 --noise 20 --event t_us=50,uf=11,pr=1,si=35 --event t_us=150,uf=4,addr=4D2258,di=3,sis=35
  COMMAND ${DUMP} --start-us 0 --threshold-db 9 --note "airspy_rx -g 16, test note"
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "run failed ${rc}")
endif()
foreach(want "commit" "Enrico Lorenzoni" "threshold_db" "9" "rate" "10000000" "s16" "timebase" "fixed"
             "airspy_rx -g 16, test note" "command" "--threshold-db" "started")
  string(FIND "${err}" "${want}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "stderr header lacks '${want}':\n${err}")
  endif()
endforeach()
string(REGEX REPLACE "\n$" "" out "${out}")
string(REPLACE "\n" ";" lines "${out}")
list(LENGTH lines n)
if(NOT n EQUAL 2)
  message(FATAL_ERROR "expected 2 stdout lines, got ${n}:\n${out}")
endif()
foreach(l IN LISTS lines)
  string(JSON type ERROR_VARIABLE jerr GET "${l}" type)
  if(jerr OR NOT type STREQUAL "uplink")
    message(FATAL_ERROR "stdout line is not a JSON uplink: ${l}")
  endif()
endforeach()

execute_process(
  COMMAND ${IQGEN} --duration-us 200 --event t_us=50,uf=11,pr=1,si=35
  COMMAND ${DUMP} --start-us 0 --quiet
  OUTPUT_QUIET ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT err STREQUAL "")
  message(FATAL_ERROR "--quiet should print nothing on stderr: '${err}'")
endif()
