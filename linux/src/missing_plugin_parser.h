// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_MISSING_PLUGIN_PARSER_H_
#define VIDEO_PLAYER_LINUX_MISSING_PLUGIN_PARSER_H_

#include <string>
#include <vector>

namespace video_player_linux {

// Canonical wire error codes matching lib/src/messages.dart
// (VideoPlayerLinuxErrorCode).
namespace error_code {
inline constexpr char kMissingCodec[] = "missing_codec";
inline constexpr char kRendererFallbackFailed[] = "renderer_fallback_failed";
inline constexpr char kGstreamerInitFailed[] = "gstreamer_init_failed";
inline constexpr char kSourceNotFound[] = "source_not_found";
inline constexpr char kNetworkError[] = "network_error";
inline constexpr char kDecodeError[] = "decode_error";
inline constexpr char kUnsupportedSource[] = "unsupported_source";
inline constexpr char kInvalidPlayerId[] = "invalid_player_id";
inline constexpr char kInvalidArgument[] = "invalid_argument";
inline constexpr char kPlaybackError[] = "playback_error";
}  // namespace error_code

// Stable GStreamer error domain quark strings and numeric enum codes mirrored
// here so this module has zero dependency on GStreamer headers.
namespace gst_error {
inline constexpr char kCoreDomain[] = "gst-core-error-quark";
inline constexpr char kLibraryDomain[] = "gst-library-error-quark";
inline constexpr char kResourceDomain[] = "gst-resource-error-quark";
inline constexpr char kStreamDomain[] = "gst-stream-error-quark";

// GstCoreError values.
inline constexpr int kCoreFailed = 1;
inline constexpr int kCoreMissingPlugin = 12;
inline constexpr int kCoreStateChange = 14;

// GstLibraryError values.
inline constexpr int kLibraryInit = 3;

// GstResourceError values.
inline constexpr int kResourceNotFound = 3;
inline constexpr int kResourceBusy = 4;
inline constexpr int kResourceOpenRead = 5;
inline constexpr int kResourceRead = 9;
inline constexpr int kResourceSettings = 13;

// GstStreamError values.
inline constexpr int kStreamFailed = 1;
inline constexpr int kStreamTypeNotFound = 4;
inline constexpr int kStreamWrongType = 5;
inline constexpr int kStreamCodecNotFound = 6;
inline constexpr int kStreamDecode = 7;
inline constexpr int kStreamDemux = 9;
inline constexpr int kStreamFormat = 11;
inline constexpr int kStreamDecrypt = 12;
inline constexpr int kStreamDecryptNoKey = 13;
}  // namespace gst_error

// Input captured from a GStreamer missing-plugin element message.
struct MissingPluginInfo {
  // Output of gst_missing_plugin_message_get_description().
  std::string description;
  // Output of gst_missing_plugin_message_get_installer_detail().
  std::string installer_detail;
};

// Structured result ready to serialize as a PlatformException / EventChannel
// error payload.
struct ClassifiedError {
  // Exact VideoPlayerLinuxErrorCode wire value.
  std::string code;
  // Always non-empty human-readable message.
  std::string message;
  std::string gstreamer_domain;
  int gstreamer_code = 0;
  std::string debug_info;
  std::vector<std::string> missing_plugins;
  std::vector<std::string> suggested_packages;
};

// Parses one or more missing-plugin records into a `missing_codec`
// ClassifiedError with deduplicated plugin names and actionable distro
// installation hints (Debian/Ubuntu apt, Fedora dnf, Arch pacman, Gentoo
// emerge, NixOS nix, and Flatpak).
ClassifiedError BuildMissingCodecError(
    const std::vector<MissingPluginInfo>& missing_plugins,
    const std::string& gstreamer_domain = "",
    int gstreamer_code = 0,
    const std::string& debug_info = "");

// Classifies a GStreamer GError (domain string + code + message + debug) into
// the exact VideoPlayerLinuxErrorCode wire contract. If `missing_plugins` is
// non-empty, promotes the error to `missing_codec` with package hints.
ClassifiedError ClassifyGStreamerError(
    const std::string& domain,
    int code,
    const std::string& message,
    const std::string& debug_info = "",
    const std::string& source_uri = "",
    const std::vector<MissingPluginInfo>& missing_plugins = {});

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_MISSING_PLUGIN_PARSER_H_
