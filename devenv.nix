# Copyright 2026 Carlos Mendonça
# SPDX-License-Identifier: BSD-3-Clause
{ pkgs, lib, ... }:
let
  gstPackages = with pkgs.gst_all_1; [
    gstreamer
    gst-plugins-base
    gst-plugins-good
    # gst-vaapi was removed in GStreamer 1.28; gst-plugins-bad provides the
    # modern gst-va VA-API hardware decoder.
    gst-plugins-bad
    gst-plugins-ugly
    gst-libav
  ];

  # devenv's `packages` list does not run pkgs.mkShell's buildInputs pkg-config
  # setup hook, so .dev outputs must be exposed in PKG_CONFIG_PATH explicitly.
  pkgConfigPackages = map lib.getDev (
    with pkgs;
    [
      gtk3
      glib
      pango
      cairo
      gdk-pixbuf
      harfbuzz
      at-spi2-core
      libepoxy
      libglvnd
      gst_all_1.gstreamer
      gst_all_1.gst-plugins-base
      gtest
    ]
  );

  runtimeLibraries =
    with pkgs;
    [
      gtk3
      glib
      libepoxy
    ]
    ++ gstPackages;
in
{
  packages =
    with pkgs;
    [
      flutter
      cmake
      ninja
      clang
      pkg-config
      gtk3
      libepoxy
      gtest
      # xvfb-run pulls in Xvfb internally (avoiding the deprecated xorg.* set).
      xvfb-run
    ]
    ++ gstPackages;

  env = {
    PKG_CONFIG_PATH = lib.makeSearchPath "lib/pkgconfig" pkgConfigPackages;
    GST_PLUGIN_SYSTEM_PATH_1_0 = lib.makeSearchPath "lib/gstreamer-1.0" gstPackages;
    LD_LIBRARY_PATH = lib.makeLibraryPath runtimeLibraries;
    CMAKE_PREFIX_PATH = "${lib.getDev pkgs.gtest}";
  };

  scripts = {
    test-dart.exec = ''
      set -euo pipefail
      flutter pub get
      dart format --output=none --set-exit-if-changed .
      dart analyze --fatal-infos --fatal-warnings
      flutter test
    '';

    test-native.exec = ''
      set -euo pipefail
      BUILD_DIR="''${TMPDIR:-/tmp}/video_player_linux_native_build"
      cmake -S linux/test -B "$BUILD_DIR" \
        -G Ninja \
        -DCMAKE_BUILD_TYPE=Debug \
        -DVIDEO_PLAYER_LINUX_ENABLE_SANITIZERS=ON
      cmake --build "$BUILD_DIR"
      ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
      UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
      ctest --test-dir "$BUILD_DIR" --output-on-failure
    '';

    test-example.exec = ''
      set -euo pipefail
      (
        cd example
        flutter pub get
        dart format --output=none --set-exit-if-changed .
        dart analyze --fatal-infos --fatal-warnings
        flutter test
        flutter build linux --debug
        VIDEO_PLAYER_LINUX_RENDERER=software \
          xvfb-run -a -s "-screen 0 1280x720x24" \
          flutter test integration_test/video_player_test.dart -d linux
      )
    '';
  };
}
