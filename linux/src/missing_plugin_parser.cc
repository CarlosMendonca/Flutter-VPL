// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "missing_plugin_parser.h"

#include <algorithm>
#include <cctype>
#include <sstream>

#include "uri_validator.h"

namespace video_player_linux {
namespace {

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

void AppendUnique(std::vector<std::string>* target, const std::string& value) {
  if (value.empty()) {
    return;
  }
  if (std::find(target->begin(), target->end(), value) == target->end()) {
    target->push_back(value);
  }
}

bool ContainsAny(const std::string& haystack,
                 const std::vector<std::string>& needles) {
  for (const auto& needle : needles) {
    if (haystack.find(needle) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void AddDistroHintsForPlugin(const std::string& lowered_blob,
                             std::vector<std::string>* hints) {
  // Hardware-accelerated VA-API decoders.
  if (ContainsAny(lowered_blob,
                  {"vaapi", "va-api", "gstvaapi", "vah264", "vah265", "vavp8",
                   "vavp9", "vaav1"})) {
    AppendUnique(hints, "apt: gstreamer1.0-vaapi gstreamer1.0-plugins-bad");
    AppendUnique(hints, "dnf: gstreamer1-vaapi gstreamer1-plugins-bad-free");
    AppendUnique(hints, "pacman: gst-plugin-va gst-plugins-bad");
    AppendUnique(
        hints,
        "emerge: media-plugins/gst-plugins-vaapi media-libs/gst-plugins-bad");
    // Nixpkgs removed gst_all_1.gst-vaapi in GStreamer 1.28; VA-API decoding
    // is provided by the gst-va plugin inside gst_all_1.gst-plugins-bad.
    AppendUnique(hints, "nix: gst_all_1.gst-plugins-bad");
    return;
  }

  // Proprietary / FFmpeg / MPEG / H.264 / H.265 / AAC / AC-3 codecs.
  if (ContainsAny(lowered_blob,
                  {"h.264", "h264", "x-h264", "h.265", "h265", "hevc",
                   "x-h265", "aac", "mpeg", "mp4", "quicktime", "ac-3", "ac3",
                   "mp3", "wmv", "wma", "asf"})) {
    AppendUnique(hints,
                 "apt: gstreamer1.0-libav gstreamer1.0-plugins-ugly "
                 "gstreamer1.0-plugins-bad");
    AppendUnique(hints,
                 "dnf: gstreamer1-plugin-libav gstreamer1-plugins-ugly-free "
                 "gstreamer1-plugins-bad-free");
    AppendUnique(hints,
                 "pacman: gst-libav gst-plugins-ugly gst-plugins-bad");
    AppendUnique(hints,
                 "emerge: media-plugins/gst-plugins-libav "
                 "media-libs/gst-plugins-ugly media-libs/gst-plugins-bad");
    AppendUnique(hints,
                 "nix: gst_all_1.gst-libav gst_all_1.gst-plugins-ugly "
                 "gst_all_1.gst-plugins-bad");
    AppendUnique(hints, "flatpak: org.freedesktop.Platform.ffmpeg-full");
    return;
  }

  // AV1 / modern open codecs in -bad / libav.
  if (ContainsAny(lowered_blob, {"av1", "x-av1", "dav1d", "hls", "dash"})) {
    AppendUnique(hints, "apt: gstreamer1.0-plugins-bad gstreamer1.0-libav");
    AppendUnique(hints,
                 "dnf: gstreamer1-plugins-bad-free gstreamer1-plugin-libav");
    AppendUnique(hints, "pacman: gst-plugins-bad gst-libav");
    AppendUnique(
        hints,
        "emerge: media-libs/gst-plugins-bad media-plugins/gst-plugins-libav");
    AppendUnique(hints,
                 "nix: gst_all_1.gst-plugins-bad gst_all_1.gst-libav");
    AppendUnique(hints, "flatpak: org.freedesktop.Platform.ffmpeg-full");
    return;
  }

  // Open codecs & containers in -base / -good (VP8, VP9, WebM, Matroska,
  // Opus, Vorbis, Ogg, FLAC, HTTP/HTTPS souphttpsrc, RTSP).
  if (ContainsAny(lowered_blob,
                  {"vp8", "vp9", "x-vp8", "x-vp9", "webm", "matroska", "opus",
                   "vorbis", "ogg", "flac", "theora", "soup", "http", "rtsp"})) {
    AppendUnique(hints,
                 "apt: gstreamer1.0-plugins-base gstreamer1.0-plugins-good");
    AppendUnique(hints,
                 "dnf: gstreamer1-plugins-base gstreamer1-plugins-good");
    AppendUnique(hints, "pacman: gst-plugins-base gst-plugins-good");
    AppendUnique(
        hints,
        "emerge: media-libs/gst-plugins-base media-libs/gst-plugins-good");
    AppendUnique(
        hints,
        "nix: gst_all_1.gst-plugins-base gst_all_1.gst-plugins-good");
    return;
  }

  // Fallback comprehensive hint set when the specific plugin family is unknown.
  AppendUnique(hints,
               "apt: gstreamer1.0-plugins-base gstreamer1.0-plugins-good "
               "gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly "
               "gstreamer1.0-libav");
  AppendUnique(hints,
               "dnf: gstreamer1-plugins-base gstreamer1-plugins-good "
               "gstreamer1-plugins-bad-free gstreamer1-plugins-ugly-free "
               "gstreamer1-plugin-libav");
  AppendUnique(hints,
               "pacman: gst-plugins-base gst-plugins-good gst-plugins-bad "
               "gst-plugins-ugly gst-libav");
  AppendUnique(hints,
               "emerge: media-libs/gst-plugins-base media-libs/gst-plugins-good "
               "media-libs/gst-plugins-bad media-libs/gst-plugins-ugly "
               "media-plugins/gst-plugins-libav");
  AppendUnique(hints,
               "nix: gst_all_1.gst-plugins-base gst_all_1.gst-plugins-good "
               "gst_all_1.gst-plugins-bad gst_all_1.gst-plugins-ugly "
               "gst_all_1.gst-libav");
  AppendUnique(hints, "flatpak: org.freedesktop.Platform.ffmpeg-full");
}

bool IsNetworkScheme(const std::string& uri) {
  const auto scheme = ExtractUriScheme(uri);
  if (!scheme.has_value()) {
    return false;
  }
  return *scheme == "http" || *scheme == "https" || *scheme == "rtsp" ||
         *scheme == "rtmp";
}

bool LooksLikeNetworkError(const std::string& message,
                           const std::string& debug_info) {
  const std::string combined = ToLowerAscii(message + " " + debug_info);
  return ContainsAny(
      combined,
      {"souphttpsrc", "gstsoup", "resolve", "hostname", "dns", "tls", "ssl",
       "certificate", "connection refused", "timed out", "timeout", "socket",
       "network", "http", "rtsp", "rtmp", "unreachable", "forbidden",
       "unauthorized", "502", "503", "504"});
}

}  // namespace

ClassifiedError BuildMissingCodecError(
    const std::vector<MissingPluginInfo>& missing_plugins,
    const std::string& gstreamer_domain,
    int gstreamer_code,
    const std::string& debug_info) {
  ClassifiedError result;
  result.code = error_code::kMissingCodec;
  result.gstreamer_domain = gstreamer_domain;
  result.gstreamer_code = gstreamer_code;
  result.debug_info = debug_info;

  for (const auto& plugin : missing_plugins) {
    const std::string label =
        !plugin.description.empty() ? plugin.description : plugin.installer_detail;
    AppendUnique(&result.missing_plugins, label);
    const std::string blob =
        ToLowerAscii(plugin.description + " " + plugin.installer_detail);
    AddDistroHintsForPlugin(blob, &result.suggested_packages);
  }

  if (result.suggested_packages.empty()) {
    AddDistroHintsForPlugin("", &result.suggested_packages);
  }

  std::ostringstream oss;
  oss << "Missing required GStreamer plugin(s)";
  if (!result.missing_plugins.empty()) {
    oss << ": ";
    for (size_t i = 0; i < result.missing_plugins.size(); ++i) {
      if (i > 0) {
        oss << ", ";
      }
      oss << result.missing_plugins[i];
    }
  }
  oss << ". Install the appropriate GStreamer codec packages for your Linux "
         "distribution.";
  result.message = oss.str();
  return result;
}

ClassifiedError ClassifyGStreamerError(
    const std::string& domain,
    int code,
    const std::string& message,
    const std::string& debug_info,
    const std::string& source_uri,
    const std::vector<MissingPluginInfo>& missing_plugins) {
  if (!missing_plugins.empty()) {
    return BuildMissingCodecError(missing_plugins, domain, code, debug_info);
  }

  ClassifiedError result;
  result.gstreamer_domain = domain;
  result.gstreamer_code = code;
  result.debug_info = debug_info;
  result.message =
      message.empty() ? "GStreamer media playback error." : message;

  if (domain == gst_error::kCoreDomain) {
    if (code == gst_error::kCoreMissingPlugin) {
      return BuildMissingCodecError({}, domain, code, debug_info);
    }
    result.code = error_code::kPlaybackError;
    return result;
  }

  if (domain == gst_error::kLibraryDomain) {
    if (code == gst_error::kLibraryInit) {
      result.code = error_code::kGstreamerInitFailed;
    } else {
      result.code = error_code::kPlaybackError;
    }
    return result;
  }

  if (domain == gst_error::kResourceDomain) {
    const bool network_uri = IsNetworkScheme(source_uri);
    const bool network_msg = LooksLikeNetworkError(message, debug_info);
    if (code == gst_error::kResourceNotFound) {
      result.code = error_code::kSourceNotFound;
      return result;
    }
    if (network_uri || network_msg) {
      result.code = error_code::kNetworkError;
      return result;
    }
    if (code == gst_error::kResourceOpenRead) {
      result.code = error_code::kSourceNotFound;
      return result;
    }
    result.code = error_code::kPlaybackError;
    return result;
  }

  if (domain == gst_error::kStreamDomain) {
    if (code == gst_error::kStreamCodecNotFound ||
        code == gst_error::kStreamTypeNotFound) {
      return BuildMissingCodecError({}, domain, code, debug_info);
    }
    if (code == gst_error::kStreamDecode || code == gst_error::kStreamDemux ||
        code == gst_error::kStreamFormat || code == gst_error::kStreamDecrypt ||
        code == gst_error::kStreamDecryptNoKey ||
        code == gst_error::kStreamWrongType) {
      result.code = error_code::kDecodeError;
      return result;
    }
    result.code = error_code::kPlaybackError;
    return result;
  }

  result.code = error_code::kPlaybackError;
  return result;
}

}  // namespace video_player_linux
