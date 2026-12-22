# Copyright 2026 The Flutter Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

cmake_minimum_required(VERSION 3.16)

set(PROJECT_NAME "video_player_linux")
project(${PROJECT_NAME} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(VIDEO_PLAYER_LINUX_ENABLE_SANITIZERS
  "Enable AddressSanitizer and UndefinedBehaviorSanitizer for development builds"
  OFF)

set(PLUGIN_NAME "video_player_linux_plugin")

find_package(PkgConfig REQUIRED)

# Required GStreamer 1.0 development packages.
set(VPL_REQUIRED_GST_MODULES
  gstreamer-1.0
  gstreamer-video-1.0
  gstreamer-app-1.0
  gstreamer-pbutils-1.0
)

set(VPL_MISSING_GST_MODULES "")
foreach(_mod IN LISTS VPL_REQUIRED_GST_MODULES)
  string(REPLACE "-" "_" _prefix "${_mod}")
  string(REPLACE "." "_" _prefix "${_prefix}")
  string(TOUPPER "${_prefix}" _prefix)
  pkg_check_modules(${_prefix} QUIET ${_mod})
  if(NOT ${_prefix}_FOUND)
    list(APPEND VPL_MISSING_GST_MODULES "${_mod}")
  endif()
endforeach()

if(VPL_MISSING_GST_MODULES)
  string(JOIN ", " _missing_str ${VPL_MISSING_GST_MODULES})
  message(FATAL_ERROR
    "video_player_linux: Missing required GStreamer development package(s): ${_missing_str}\n"
    "\n"
    "Install GStreamer 1.0 development headers for your Linux distribution:\n"
    "  Ubuntu / Debian:\n"
    "    sudo apt install libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-plugins-base gstreamer1.0-plugins-good\n"
    "  Fedora:\n"
    "    sudo dnf install gstreamer1-devel gstreamer1-plugins-base-devel gstreamer1-plugins-good\n"
    "  Arch Linux:\n"
    "    sudo pacman -S gstreamer gst-plugins-base gst-plugins-good\n"
    "  Gentoo:\n"
    "    emerge --ask media-libs/gstreamer media-libs/gst-plugins-base media-libs/gst-plugins-good\n"
    "  NixOS:\n"
    "    nix develop (or add pkg-config, gst_all_1.gstreamer.dev, gst_all_1.gst-plugins-base.dev, and gst_all_1.gst-plugins-good to your Nix shell/flake)\n"
  )
endif()

pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET
  gstreamer-1.0
  gstreamer-video-1.0
  gstreamer-app-1.0
  gstreamer-pbutils-1.0
)

# Optional GStreamer OpenGL integration for Tier 1 zero-copy FlTextureGL path.
pkg_check_modules(GSTREAMER_GL QUIET IMPORTED_TARGET gstreamer-gl-1.0)
pkg_check_modules(EPOXY QUIET IMPORTED_TARGET epoxy)

set(VPL_HAVE_GSTREAMER_GL 0)
if(GSTREAMER_GL_FOUND AND EPOXY_FOUND)
  set(VPL_HAVE_GSTREAMER_GL 1)
  message(STATUS
    "video_player_linux: gstreamer-gl-1.0 (${GSTREAMER_GL_VERSION}) and epoxy found; "
    "building with Tier 1 FlTextureGL + Tier 2 FlPixelBufferTexture fallback.")
else()
  message(WARNING
    "video_player_linux: gstreamer-gl-1.0 or epoxy development headers not found; "
    "compiling with HAVE_GSTREAMER_GL=0 (FlPixelBufferTexture software fallback only). "
    "For OpenGL texture acceleration install libgstreamer-plugins-base1.0-dev and libepoxy-dev "
    "(Gentoo: emerge media-libs/gst-plugins-base with USE=\"opengl\" and media-libs/libepoxy; "
    "NixOS: add gst_all_1.gst-plugins-base.dev and libepoxy.dev).")
endif()

set(VPL_SOURCES
  "src/uri_validator.cc"
  "src/missing_plugin_parser.cc"
  "src/fallback_policy.cc"
  "src/frame_buffer.cc"
  "src/event_queue.cc"
  "src/pixel_buffer_texture.cc"
  "src/gst_video_player.cc"
  "src/video_player_linux_plugin.cc"
)

if(VPL_HAVE_GSTREAMER_GL)
  list(APPEND VPL_SOURCES "src/gl_texture.cc")
endif()

add_library(${PLUGIN_NAME} SHARED ${VPL_SOURCES})

if(COMMAND apply_standard_settings)
  apply_standard_settings(${PLUGIN_NAME})
endif()

set_target_properties(${PLUGIN_NAME} PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  C_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

target_compile_definitions(${PLUGIN_NAME} PRIVATE
  FLUTTER_PLUGIN_IMPL
  HAVE_GSTREAMER_GL=${VPL_HAVE_GSTREAMER_GL}
)

target_compile_options(${PLUGIN_NAME} PRIVATE
  -Wall
  -Wextra
  -Werror
  -Wformat=2
  -Wformat-security
  -fstack-protector-strong
  $<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=2>
)

if(VIDEO_PLAYER_LINUX_ENABLE_SANITIZERS)
  target_compile_options(${PLUGIN_NAME} PRIVATE
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
  )
  target_link_options(${PLUGIN_NAME} PRIVATE
    -fsanitize=address,undefined
  )
endif()

target_include_directories(${PLUGIN_NAME}
  INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(${PLUGIN_NAME} PRIVATE
  flutter
  PkgConfig::GTK
  PkgConfig::GSTREAMER
)

if(VPL_HAVE_GSTREAMER_GL)
  target_link_libraries(${PLUGIN_NAME} PRIVATE
    PkgConfig::GSTREAMER_GL
    PkgConfig::EPOXY
  )
endif()

# Export bundled libraries variable expected by Flutter's plugin CMake harness.
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(video_player_linux_bundled_libraries "" PARENT_SCOPE)
endif()
