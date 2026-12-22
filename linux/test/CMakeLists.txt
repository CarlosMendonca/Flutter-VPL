# Copyright 2026 Carlos Mendonça
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.16)
project(video_player_linux_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(VIDEO_PLAYER_LINUX_ENABLE_SANITIZERS
  "Build native unit tests with AddressSanitizer and UndefinedBehaviorSanitizer"
  ON)
option(VIDEO_PLAYER_LINUX_FETCH_GTEST
  "Download GoogleTest via FetchContent when system GTest is unavailable"
  OFF)

include(CTest)

find_package(Threads REQUIRED)
find_package(GTest QUIET)

set(VPL_USE_GTEST 0)
if(GTest_FOUND)
  message(STATUS "video_player_linux tests: using system GoogleTest")
  set(VPL_USE_GTEST 1)
elseif(VIDEO_PLAYER_LINUX_FETCH_GTEST)
  message(STATUS "video_player_linux tests: fetching GoogleTest via FetchContent")
  include(FetchContent)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  set(VPL_USE_GTEST 1)
else()
  message(STATUS "video_player_linux tests: system GTest not found; using built-in test harness")
endif()

set(VPL_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src")

add_library(video_player_linux_core STATIC
  "${VPL_SRC_DIR}/uri_validator.cc"
  "${VPL_SRC_DIR}/missing_plugin_parser.cc"
  "${VPL_SRC_DIR}/fallback_policy.cc"
  "${VPL_SRC_DIR}/gl_resource_tracker.cc"
  "${VPL_SRC_DIR}/frame_buffer.cc"
  "${VPL_SRC_DIR}/event_queue.cc"
)

target_include_directories(video_player_linux_core PUBLIC "${VPL_SRC_DIR}")

target_compile_options(video_player_linux_core PRIVATE
  -Wall
  -Wextra
  -Werror
  -Wformat=2
  -Wformat-security
  -fstack-protector-strong
  $<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=2>
)

if(VIDEO_PLAYER_LINUX_ENABLE_SANITIZERS)
  target_compile_options(video_player_linux_core PUBLIC
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
  )
  target_link_options(video_player_linux_core PUBLIC
    -fsanitize=address,undefined
  )
endif()

add_executable(video_player_linux_unit_tests
  uri_validator_test.cc
  missing_plugin_parser_test.cc
  fallback_policy_test.cc
  gl_resource_tracker_test.cc
  frame_buffer_test.cc
  event_queue_test.cc
  test_main.cc
)

target_compile_definitions(video_player_linux_unit_tests PRIVATE
  VIDEO_PLAYER_LINUX_USE_GTEST=${VPL_USE_GTEST}
)

target_compile_options(video_player_linux_unit_tests PRIVATE
  -Wall
  -Wextra
  -Werror
  -Wformat=2
  -Wformat-security
  -fstack-protector-strong
)

target_link_libraries(video_player_linux_unit_tests PRIVATE
  video_player_linux_core
  Threads::Threads
)

if(VPL_USE_GTEST)
  target_link_libraries(video_player_linux_unit_tests PRIVATE
    GTest::gtest
    GTest::gtest_main
  )
endif()

add_test(NAME video_player_linux_unit_tests COMMAND video_player_linux_unit_tests)
