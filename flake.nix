# Copyright 2026 Carlos Mendonça
# SPDX-License-Identifier: BSD-3-Clause
{
  description = "Development shell for video_player_linux (Flutter Linux GStreamer plugin)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    { nixpkgs, ... }:
    let
      supportedSystems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      forAllSystems =
        f:
        nixpkgs.lib.genAttrs supportedSystems (
          system:
          f {
            pkgs = import nixpkgs {
              inherit system;
            };
          }
        );
    in
    {
      devShells = forAllSystems (
        { pkgs }:
        let
          gstPackages = with pkgs.gst_all_1; [
            gstreamer
            gst-plugins-base
            gst-plugins-good
            # gst-vaapi was removed in GStreamer 1.28; gst-plugins-bad provides
            # the modern gst-va VA-API hardware decoder.
            gst-plugins-bad
            gst-plugins-ugly
            gst-libav
          ];

          gstPluginPath = pkgs.lib.makeSearchPath "lib/gstreamer-1.0" gstPackages;
        in
        {
          default = pkgs.mkShell {
            name = "video-player-linux-dev";

            nativeBuildInputs = with pkgs; [
              flutter
              cmake
              ninja
              clang
              pkg-config
              # xvfb-run pulls in Xvfb internally (avoiding the deprecated
              # xorg.* package set).
              xvfb-run
            ];

            buildInputs =
              with pkgs;
              [
                gtk3
                libepoxy
                # gstreamer-1.0.pc lists libunwind and libdw (elfutils) in
                # Requires.private; include them explicitly so pkg-config always
                # resolves them even when nixpkgs does not propagate them from
                # gstreamer.dev.
                libunwind
                elfutils
                gtest
              ]
              ++ gstPackages;

            shellHook = ''
              export GST_PLUGIN_SYSTEM_PATH_1_0="${gstPluginPath}''${GST_PLUGIN_SYSTEM_PATH_1_0:+:$GST_PLUGIN_SYSTEM_PATH_1_0}"
            '';
          };
        }
      );
    };
}
