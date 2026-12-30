cmake_minimum_required(VERSION 3.20)
project(XemEngine VERSION 0.1.0 LANGUAGES CXX C)

# XEM ENGINE - AI-native lightweight game engine
# One static engine library + one CLI + tests. Zero mandatory external deps:
# Lua and stb are vendored under third_party/.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(XEM_BUILD_TESTS "Build unit/integration tests" ON)
option(XEM_BUILD_BENCH "Build performance benchmarks" ON)

if(NOT XEM_WARNINGS)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall>
      $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-parameter>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-sign-compare>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-variable>)
  endif()
endif()

# ---------------------------------------------------------------------------
# vendored Lua 5.4 (scripting). Generic core, no platform-specific libs opened.
# ---------------------------------------------------------------------------
file(GLOB XEM_LUA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/src/*.c")
list(REMOVE_ITEM XEM_LUA_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/src/lua.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/src/luac.c")
add_library(xem_lua STATIC ${XEM_LUA_SOURCES})
target_include_directories(xem_lua PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/src")
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(xem_lua PRIVATE -w)
endif()

# ---------------------------------------------------------------------------
# engine library (all engine/ sources; editor web assets are embedded)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE XEM_ENGINE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/*.cpp")

add_library(xem_engine STATIC ${XEM_ENGINE_SOURCES})
target_include_directories(xem_engine PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/engine"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/src")
target_link_libraries(xem_engine PUBLIC xem_lua)
find_package(Threads REQUIRED)
target_link_libraries(xem_engine PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX)
  target_link_libraries(xem_engine PUBLIC m)
endif()

# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
add_executable(xem "${CMAKE_CURRENT_SOURCE_DIR}/cli/main.cpp")
target_link_libraries(xem PRIVATE xem_engine)
set_target_properties(xem PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# tests + benchmarks
# ---------------------------------------------------------------------------
if(XEM_BUILD_TESTS)
  enable_testing()
  file(GLOB_RECURSE XEM_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/*.cpp")
  add_executable(xem_tests ${XEM_TEST_SOURCES})
  target_include_directories(xem_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/engine" "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  target_link_libraries(xem_tests PRIVATE xem_engine)
  set_target_properties(xem_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  add_test(NAME xem_all_tests COMMAND xem_tests)
endif()

if(XEM_BUILD_BENCH)
  add_executable(xem_bench "${CMAKE_CURRENT_SOURCE_DIR}/tests/performance/bench_main.cpp")
  target_link_libraries(xem_bench PRIVATE xem_engine)
  set_target_properties(xem_bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

message(STATUS "XEM Engine 0.1.0 configured: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
