// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "uri_validator.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

#include "missing_plugin_parser.h"
#include "test_harness.h"

namespace video_player_linux {
namespace {

TEST(UriValidatorTest, AllowsValidMediaSchemes) {
  EXPECT_TRUE(ValidateMediaUri("http://example.com/video.mp4").ok);
  EXPECT_TRUE(ValidateMediaUri("https://example.com:8443/path/v.m3u8?a=1").ok);
  EXPECT_TRUE(ValidateMediaUri("HTTPS://EXAMPLE.COM/video.mp4").ok);
  EXPECT_TRUE(ValidateMediaUri("file:///home/user/video.mp4").ok);
  EXPECT_TRUE(ValidateMediaUri("rtsp://stream.example.com:554/live").ok);
  EXPECT_TRUE(ValidateMediaUri("rtmp://live.example.com/app/key").ok);
}

TEST(UriValidatorTest, RejectsDisallowedSchemes) {
  const auto js = ValidateMediaUri("javascript:alert(1)");
  EXPECT_FALSE(js.ok);
  EXPECT_EQ(js.error_code, error_code::kUnsupportedSource);
  EXPECT_FALSE(js.error_message.empty());

  const auto data = ValidateMediaUri("data:video/mp4;base64,AAAA");
  EXPECT_FALSE(data.ok);
  EXPECT_EQ(data.error_code, error_code::kUnsupportedSource);

  const auto ftp = ValidateMediaUri("ftp://example.com/video.mp4");
  EXPECT_FALSE(ftp.ok);
  EXPECT_EQ(ftp.error_code, error_code::kUnsupportedSource);

  const auto content = ValidateMediaUri("content://media/external/video/1");
  EXPECT_FALSE(content.ok);
  EXPECT_EQ(content.error_code, error_code::kUnsupportedSource);

  const auto fd = ValidateMediaUri("fd://0");
  EXPECT_FALSE(fd.ok);
  EXPECT_EQ(fd.error_code, error_code::kUnsupportedSource);
}

TEST(UriValidatorTest, RejectsMalformedAndControlCharacters) {
  EXPECT_FALSE(ValidateMediaUri("").ok);
  EXPECT_FALSE(ValidateMediaUri("not-a-uri").ok);
  EXPECT_FALSE(ValidateMediaUri("https://").ok);
  EXPECT_FALSE(ValidateMediaUri("http:///no-host").ok);
  EXPECT_FALSE(ValidateMediaUri("file://relative/path.mp4").ok);
  EXPECT_FALSE(ValidateMediaUri("https://example.com/a\r\nb").ok);
  EXPECT_FALSE(ValidateMediaUri("https://example.com/a\nb").ok);

  std::string with_nul = "https://example.com/video.mp4";
  with_nul.push_back('\0');
  with_nul += ".txt";
  EXPECT_FALSE(ValidateMediaUri(with_nul).ok);
}

TEST(UriValidatorTest, ResolvesFileSourcePathsAndUris) {
  const auto from_uri = ResolveFileSourceToUri("file:///tmp/clip.mp4");
  ASSERT_TRUE(from_uri.ok);
  EXPECT_EQ(from_uri.value, "file:///tmp/clip.mp4");

  const auto from_path = ResolveFileSourceToUri("/tmp/my clip #1.mp4");
  ASSERT_TRUE(from_path.ok);
  EXPECT_EQ(from_path.value, "file:///tmp/my%20clip%20%231.mp4");

  EXPECT_FALSE(ResolveFileSourceToUri("relative/clip.mp4").ok);
  EXPECT_FALSE(ResolveFileSourceToUri("http://example.com/clip.mp4").ok);
  EXPECT_FALSE(ResolveFileSourceToUri("").ok);
}

TEST(UriValidatorTest, ResolvesValidAssetPaths) {
  const auto app_asset = ResolveAssetPathToUri(
      "/opt/app/data/flutter_assets", "assets/videos/intro.mp4");
  ASSERT_TRUE(app_asset.ok);
  EXPECT_EQ(app_asset.value,
            "file:///opt/app/data/flutter_assets/assets/videos/intro.mp4");

  const auto pkg_asset = ResolveAssetPathToUri(
      "/opt/app/data/flutter_assets", "assets/sample.mp4", "my_pkg");
  ASSERT_TRUE(pkg_asset.ok);
  EXPECT_EQ(pkg_asset.value,
            "file:///opt/app/data/flutter_assets/packages/my_pkg/assets/"
            "sample.mp4");

  // Avoid duplicating packages/<pkg>/ if caller already prefixed it.
  const auto already_prefixed = ResolveAssetPathToUri(
      "/opt/app/data/flutter_assets", "packages/my_pkg/assets/sample.mp4",
      "my_pkg");
  ASSERT_TRUE(already_prefixed.ok);
  EXPECT_EQ(already_prefixed.value,
            "file:///opt/app/data/flutter_assets/packages/my_pkg/assets/"
            "sample.mp4");
}

TEST(UriValidatorTest, RejectsAssetTraversalAndEscapes) {
  EXPECT_FALSE(
      ResolveAssetPathToUri("/opt/app/data/flutter_assets", "../secret.mp4")
          .ok);
  EXPECT_FALSE(ResolveAssetPathToUri("/opt/app/data/flutter_assets",
                                     "assets/../../etc/passwd")
                   .ok);
  EXPECT_FALSE(ResolveAssetPathToUri("/opt/app/data/flutter_assets",
                                     "assets/%2e%2e/secret.mp4")
                   .ok);
  EXPECT_FALSE(ResolveAssetPathToUri("/opt/app/data/flutter_assets",
                                     "assets/%2E%2E/secret.mp4")
                   .ok);
  EXPECT_FALSE(
      ResolveAssetPathToUri("/opt/app/data/flutter_assets", "/etc/passwd").ok);
  EXPECT_FALSE(ResolveAssetPathToUri("/opt/app/data/flutter_assets",
                                     "assets\\..\\secret.mp4")
                   .ok);
  EXPECT_FALSE(ResolveAssetPathToUri("/opt/app/data/flutter_assets",
                                     "assets/ok.mp4", "../evil_pkg")
                   .ok);

  std::string nul_asset = "assets/ok.mp4";
  nul_asset.push_back('\0');
  EXPECT_FALSE(
      ResolveAssetPathToUri("/opt/app/data/flutter_assets", nul_asset).ok);
}

TEST(UriValidatorTest, RejectsSymlinkEscapeOutsideAssetsDir) {
  namespace fs = std::filesystem;
  const fs::path base =
      fs::temp_directory_path() / "vpl_uri_validator_symlink_test";
  std::error_code ec;
  fs::remove_all(base, ec);
  const fs::path assets_dir = base / "data" / "flutter_assets";
  const fs::path outside_file = base / "outside_secret.mp4";
  fs::create_directories(assets_dir, ec);
  ASSERT_FALSE(static_cast<bool>(ec));
  {
    std::ofstream out(outside_file);
    out << "secret";
  }
  const fs::path symlink_path = assets_dir / "escape.mp4";
  fs::create_symlink(outside_file, symlink_path, ec);
  ASSERT_FALSE(static_cast<bool>(ec));

  const auto res = ResolveAssetPathToUri(assets_dir.string(), "escape.mp4");
  EXPECT_FALSE(res.ok);
  EXPECT_EQ(res.error_code, error_code::kInvalidArgument);

  fs::remove_all(base, ec);
}

TEST(UriValidatorTest, SanitizesHttpHeadersAndBlocksCrlfInjection) {
  const auto good = SanitizeHttpHeaders({
      {"Authorization", "Bearer token123"},
      {"User-Agent", "FlutterLinux/1.0"},
      {"X-Custom-Header", "value; foo=bar"},
  });
  ASSERT_TRUE(good.ok);
  EXPECT_EQ(good.value.size(), 3u);
  EXPECT_EQ(good.value.at("Authorization"), "Bearer token123");

  const auto crlf_value = SanitizeHttpHeaders({
      {"X-Test", "ok\r\nX-Injected: evil"},
  });
  EXPECT_FALSE(crlf_value.ok);
  EXPECT_EQ(crlf_value.error_code, error_code::kInvalidArgument);

  const auto lf_value = SanitizeHttpHeaders({{"X-Test", "ok\nevil"}});
  EXPECT_FALSE(lf_value.ok);

  const auto bad_name = SanitizeHttpHeaders({{"Bad Header:Name", "val"}});
  EXPECT_FALSE(bad_name.ok);

  const auto empty_name = SanitizeHttpHeaders({{"", "val"}});
  EXPECT_FALSE(empty_name.ok);

  std::string nul_val = "abc";
  nul_val.push_back('\0');
  EXPECT_FALSE(SanitizeHttpHeaders({{"X-Nul", nul_val}}).ok);
}

TEST(UriValidatorTest, ValidatesNumericBounds) {
  // Volume
  EXPECT_TRUE(ValidateVolume(0.0).ok);
  EXPECT_TRUE(ValidateVolume(0.5).ok);
  EXPECT_TRUE(ValidateVolume(1.0).ok);
  EXPECT_FALSE(ValidateVolume(-0.01).ok);
  EXPECT_FALSE(ValidateVolume(1.01).ok);
  EXPECT_FALSE(ValidateVolume(std::numeric_limits<double>::quiet_NaN()).ok);
  EXPECT_FALSE(ValidateVolume(std::numeric_limits<double>::infinity()).ok);

  // Speed
  EXPECT_TRUE(ValidatePlaybackSpeed(0.25).ok);
  EXPECT_TRUE(ValidatePlaybackSpeed(1.0).ok);
  EXPECT_TRUE(ValidatePlaybackSpeed(4.0).ok);
  EXPECT_FALSE(ValidatePlaybackSpeed(0.0).ok);
  EXPECT_FALSE(ValidatePlaybackSpeed(-1.0).ok);
  EXPECT_FALSE(
      ValidatePlaybackSpeed(std::numeric_limits<double>::quiet_NaN()).ok);
  EXPECT_FALSE(
      ValidatePlaybackSpeed(std::numeric_limits<double>::infinity()).ok);

  // Position
  EXPECT_TRUE(ValidatePositionMs(0).ok);
  EXPECT_TRUE(ValidatePositionMs(60000).ok);
  EXPECT_FALSE(ValidatePositionMs(-1).ok);
  EXPECT_FALSE(ValidatePositionMs(std::numeric_limits<int64_t>::max()).ok);

  // Track ID
  const auto t0 = ValidateTrackId("0");
  ASSERT_TRUE(t0.ok);
  EXPECT_EQ(t0.value, 0);
  const auto t12 = ValidateTrackId("12");
  ASSERT_TRUE(t12.ok);
  EXPECT_EQ(t12.value, 12);
  EXPECT_FALSE(ValidateTrackId("").ok);
  EXPECT_FALSE(ValidateTrackId("-1").ok);
  EXPECT_FALSE(ValidateTrackId("abc").ok);
  EXPECT_FALSE(ValidateTrackId("1a").ok);
  EXPECT_FALSE(ValidateTrackId("99999999999999999999").ok);
}

}  // namespace
}  // namespace video_player_linux
