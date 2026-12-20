# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# Writes ${OUT} with the git commit of ${SRC}; rewritten only when it changes (no needless rebuilds).
execute_process(COMMAND git -C "${SRC}" describe --always --dirty --abbrev=12 --match "v*"
                OUTPUT_VARIABLE desc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
execute_process(COMMAND git -C "${SRC}" log -1 --format=%cI
                OUTPUT_VARIABLE date OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT rc EQUAL 0 OR desc STREQUAL "")
  set(desc "unknown")
  set(date "unknown")
endif()
set(content "#pragma once\n#define DUMP1030_GIT_COMMIT \"${desc}\"\n#define DUMP1030_GIT_DATE \"${date}\"\n")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT "${old}" STREQUAL "${content}")
  file(WRITE "${OUT}" "${content}")
endif()
