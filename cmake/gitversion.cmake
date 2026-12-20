# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Enrico Lorenzoni
# Writes ${OUT} with the git commit of ${SRC}; rewritten only when it changes (no needless rebuilds).
# The commit is always a plain hash (+ -dirty); a release tag, if any, goes in a separate field.
execute_process(COMMAND git -C "${SRC}" rev-parse --short=12 HEAD
                OUTPUT_VARIABLE hash OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
if(rc EQUAL 0 AND NOT hash STREQUAL "")
  execute_process(COMMAND git -C "${SRC}" diff --quiet HEAD -- RESULT_VARIABLE dirty ERROR_QUIET)
  if(NOT dirty EQUAL 0)
    string(APPEND hash "-dirty")
  endif()
  execute_process(COMMAND git -C "${SRC}" log -1 --format=%cI
                  OUTPUT_VARIABLE date OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND git -C "${SRC}" describe --tags --match "v*" --abbrev=0
                  OUTPUT_VARIABLE tag OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
else()
  set(hash "unknown")
  set(date "unknown")
  set(tag "")
endif()
set(content "#pragma once\n#define DUMP1030_GIT_COMMIT \"${hash}\"\n#define DUMP1030_GIT_DATE \"${date}\"\n#define DUMP1030_GIT_TAG \"${tag}\"\n")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT "${old}" STREQUAL "${content}")
  file(WRITE "${OUT}" "${content}")
endif()
