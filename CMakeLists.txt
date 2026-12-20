cmake_minimum_required(VERSION 3.19)  # string(JSON) in the CLI tests
project(dump1030 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

add_library(dump1030core STATIC
  src/crc.cpp
  src/uplink.cpp
  src/modulator.cpp
  src/detector.cpp
  src/timebase.cpp
  src/output.cpp)
target_include_directories(dump1030core PUBLIC include)

# git commit baked into the binary, refreshed at every build
set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(gitversion
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${GEN_DIR}/dump1030_version.hpp
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/gitversion.cmake
  BYPRODUCTS ${GEN_DIR}/dump1030_version.hpp)

add_executable(dump1030 src/main.cpp)
target_link_libraries(dump1030 PRIVATE dump1030core)
add_dependencies(dump1030 gitversion)
target_include_directories(dump1030 PRIVATE ${GEN_DIR})
target_compile_definitions(dump1030 PRIVATE DUMP1030_VERSION="${PROJECT_VERSION}"
                                            DUMP1030_BUILD_TYPE="$<CONFIG>")

add_executable(iqgen tools/iqgen.cpp)
target_link_libraries(iqgen PRIVATE dump1030core)

include(CTest)
if(BUILD_TESTING)
  add_executable(unit_tests
    tests/main.cpp
    tests/test_crc.cpp
    tests/test_uplink.cpp
    tests/test_demod.cpp
    tests/test_stream.cpp
    tests/test_timebase.cpp
    tests/test_output.cpp)
  target_link_libraries(unit_tests PRIVATE dump1030core)
  add_test(NAME unit_tests COMMAND unit_tests)
  add_test(NAME cli_roundtrip
    COMMAND ${CMAKE_COMMAND}
      -DIQGEN=$<TARGET_FILE:iqgen> -DDUMP=$<TARGET_FILE:dump1030>
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_roundtrip.cmake)
  add_test(NAME cli_info
    COMMAND ${CMAKE_COMMAND}
      -DIQGEN=$<TARGET_FILE:iqgen> -DDUMP=$<TARGET_FILE:dump1030>
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_info.cmake)
  add_test(NAME cli_badargs
    COMMAND ${CMAKE_COMMAND} -DDUMP=$<TARGET_FILE:dump1030> -DIQGEN=$<TARGET_FILE:iqgen>
      -DSCRIPTS=${CMAKE_CURRENT_SOURCE_DIR}/scripts
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_badargs.cmake)
endif()

install(TARGETS dump1030 iqgen RUNTIME DESTINATION bin)
