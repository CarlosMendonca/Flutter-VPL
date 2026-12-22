# Copyright 2026 The Flutter Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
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
            gst-plugins-bad
            gst-plugins-ugly
            gst-libav
            gst-vaapi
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
              xvfb-run
              xorg.xorgserver
            ];

            buildInputs =
              with pkgs;
              [
                gtk3
                libepoxy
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
