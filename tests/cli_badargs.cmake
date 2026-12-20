# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# Invalid numeric options must be rejected with exit code 2, not run with garbage.
foreach(args "--rate;-5" "--rate;abc" "--rate;nan" "--threshold-db;x" "--min-votes;0" "--format;u8" "--gap-us;-1" "--rate")
  execute_process(COMMAND ${DUMP} ${args} INPUT_FILE /dev/null RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT rc EQUAL 2)
    message(FATAL_ERROR "dump1030 ${args}: expected exit 2, got ${rc}")
  endif()
endforeach()
# A read error (stdin is a directory) must fail, not look like a clean end of stream.
execute_process(COMMAND ${DUMP} --input ${CMAKE_CURRENT_LIST_DIR} RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
  message(FATAL_ERROR "reading a directory should fail")
endif()
