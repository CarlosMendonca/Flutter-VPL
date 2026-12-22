// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "missing_plugin_parser.h"

#include <algorithm>
#include <string>
#include <vector>

#include "test_harness.h"

namespace video_player_linux {
namespace {

bool ContainsSubstring(const std::vector<std::string>& list,
                       const std::string& needle) {
  return std::any_of(list.begin(), list.end(), [&](const std::string& item) {
    return item.find(needle) != std::string::npos;
  });
}

TEST(MissingPluginParserTest, ParsesH264AndAacWithDistroAndFlatpakHints) {
  const auto err = BuildMissingCodecError({
      {"H.264 (Main Profile) decoder",
       "gstreamer|1.0|app|H.264 decoder|decoder-video/x-h264"},
      {"MPEG-4 AAC decoder",
       "gstreamer|1.0|app|AAC decoder|decoder-audio/mpeg, mpegversion=(int)4"},
      {"H.264 (Main Profile) decoder",
       "gstreamer|1.0|app|H.264 decoder|decoder-video/x-h264"},
  });

  EXPECT_EQ(err.code, error_code::kMissingCodec);
  EXPECT_FALSE(err.message.empty());
  EXPECT_EQ(err.missing_plugins.size(), 2u);
  EXPECT_EQ(err.missing_plugins[0], "H.264 (Main Profile) decoder");
  EXPECT_EQ(err.missing_plugins[1], "MPEG-4 AAC decoder");

  // Distro hints across apt, dnf, pacman, and Flatpak.
  EXPECT_TRUE(ContainsSubstring(err.suggested_packages, "gstreamer1.0-libav"));
  EXPECT_TRUE(
      ContainsSubstring(err.suggested_packages, "gstreamer1.0-plugins-ugly"));
  EXPECT_TRUE(
      ContainsSubstring(err.suggested_packages, "gstreamer1-plugin-libav"));
  EXPECT_TRUE(ContainsSubstring(err.suggested_packages, "gst-libav"));
  EXPECT_TRUE(ContainsSubstring(err.suggested_packages, "ffmpeg-full"));
}

TEST(MissingPluginParserTest, ParsesVp9AndOpusHints) {
  const auto err = BuildMissingCodecError({
      {"VP9 decoder", "gstreamer|1.0|app|VP9 decoder|decoder-video/x-vp9"},
      {"Opus decoder", "gstreamer|1.0|app|Opus decoder|decoder-audio/x-opus"},
  });

  EXPECT_EQ(err.code, error_code::kMissingCodec);
  EXPECT_TRUE(
      ContainsSubstring(err.suggested_packages, "gstreamer1.0-plugins-good"));
  EXPECT_TRUE(
      ContainsSubstring(err.suggested_packages, "gstreamer1.0-plugins-base"));
}

TEST(MissingPluginParserTest, ParsesAv1Hints) {
  const auto err = BuildMissingCodecError({
      {"AV1 decoder", "gstreamer|1.0|app|AV1 decoder|decoder-video/x-av1"},
  });

  EXPECT_EQ(err.code, error_code::kMissingCodec);
  EXPECT_TRUE(
      ContainsSubstring(err.suggested_packages, "gstreamer1.0-plugins-bad"));
  EXPECT_TRUE(ContainsSubstring(err.suggested_packages, "gst-plugins-bad"));
}

TEST(MissingPluginParserTest, PromotesErrorWhenMissingPluginsRecorded) {
  const auto err = ClassifyGStreamerError(
      gst_error::kStreamDomain, gst_error::kStreamCodecNotFound,
      "Your GStreamer installation is missing a plug-in.", "gstdecodebin2.c",
      "file:///tmp/video.mp4",
      {{"H.265 decoder", "gstreamer|1.0|app|HEVC|decoder-video/x-h265"}});

  EXPECT_EQ(err.code, error_code::kMissingCodec);
  EXPECT_EQ(err.gstreamer_domain, gst_error::kStreamDomain);
  EXPECT_EQ(err.gstreamer_code, gst_error::kStreamCodecNotFound);
  EXPECT_FALSE(err.missing_plugins.empty());
  EXPECT_FALSE(err.suggested_packages.empty());
}

TEST(MissingPluginParserTest, MapsGStreamerErrorDomainsToProtocolCodes) {
  // Missing plugin core error
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kCoreDomain,
                                   gst_error::kCoreMissingPlugin,
                                   "Missing plugin")
                .code,
            error_code::kMissingCodec);

  // Resource not found
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kResourceDomain,
                                   gst_error::kResourceNotFound,
                                   "Resource not found", "",
                                   "file:///missing.mp4")
                .code,
            error_code::kSourceNotFound);

  // Network resource errors (HTTP/TLS/DNS)
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kResourceDomain,
                                   gst_error::kResourceOpenRead,
                                   "Could not resolve hostname",
                                   "gstsouphttpsrc.c",
                                   "https://bad.invalid/video.mp4")
                .code,
            error_code::kNetworkError);

  EXPECT_EQ(ClassifyGStreamerError(gst_error::kResourceDomain,
                                   gst_error::kResourceRead,
                                   "TLS handshake failed", "",
                                   "https://example.com/video.mp4")
                .code,
            error_code::kNetworkError);

  // Local file open error -> source_not_found
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kResourceDomain,
                                   gst_error::kResourceOpenRead,
                                   "Permission denied", "",
                                   "file:///root/secret.mp4")
                .code,
            error_code::kSourceNotFound);

  // Stream decode / demux errors
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kStreamDomain,
                                   gst_error::kStreamDecode, "Invalid bitstream")
                .code,
            error_code::kDecodeError);
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kStreamDomain,
                                   gst_error::kStreamDemux, "Corrupt MP4 atom")
                .code,
            error_code::kDecodeError);

  // Library init error
  EXPECT_EQ(ClassifyGStreamerError(gst_error::kLibraryDomain,
                                   gst_error::kLibraryInit, "Init failed")
                .code,
            error_code::kGstreamerInitFailed);

  // Fallback generic error always has non-empty message
  const auto unknown = ClassifyGStreamerError("unknown-domain", 99, "");
  EXPECT_EQ(unknown.code, error_code::kPlaybackError);
  EXPECT_FALSE(unknown.message.empty());
}

}  // namespace
}  // namespace video_player_linux
