# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# Invalid options must be rejected with exit code 2, not run with garbage.
foreach(args "--rate;-5" "--rate;abc" "--rate;nan" "--threshold-db;x" "--min-votes;0" "--min-votes;10.9"
             "--format;u8" "--gap-us;-1" "--rate" "--start-us;1e17" "--start-us;9000000000000000"
             "--start-us;1.0001")
  execute_process(COMMAND ${DUMP} ${args} INPUT_FILE /dev/null RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT rc EQUAL 2)
    message(FATAL_ERROR "dump1030 ${args}: expected exit 2, got ${rc}")
  endif()
endforeach()
foreach(args "--event;uf=abc" "--event;t_us=50,uf=7" "--duration-us;-1" "--event;t_us=nan,uf=11"
             "--format;u8" "--noise;-1" "--event;t_us=50,uf=11,bogus=1" "--rate;0" "--event;t_us=50,uf=4,addr=XYZ")
  execute_process(COMMAND ${IQGEN} ${args} RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT rc EQUAL 2)
    message(FATAL_ERROR "iqgen ${args}: expected exit 2, got ${rc}")
  endif()
endforeach()
# A read error (input is a directory) must fail, not look like a clean end of stream.
execute_process(COMMAND ${DUMP} --input ${CMAKE_CURRENT_LIST_DIR} RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "reading a directory should fail")
endif()
# A write error (disk full) must fail too: a capture must never be lost silently.
if(EXISTS /dev/full)
  execute_process(COMMAND ${IQGEN} --duration-us 300 --event t_us=50,uf=11,pr=1,si=35
                  COMMAND ${DUMP} --start-us 0 --quiet
                  OUTPUT_FILE /dev/full RESULTS_VARIABLE rcs ERROR_QUIET)
  list(GET rcs 1 rc)
  if(rc EQUAL 0)
    message(FATAL_ERROR "writing to /dev/full should fail")
  endif()
endif()
# The E200 launcher fixes rate, format and input itself: overriding them must be refused up front.
foreach(args "--rate;8000000" "--format;f32" "--input;/dev/null")
  execute_process(COMMAND bash ${SCRIPTS}/run-e200.sh ${args} RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT rc EQUAL 2)
    message(FATAL_ERROR "run-e200.sh ${args}: expected exit 2, got ${rc}")
  endif()
endforeach()
