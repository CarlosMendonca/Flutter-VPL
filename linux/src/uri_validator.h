// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_URI_VALIDATOR_H_
#define VIDEO_PLAYER_LINUX_URI_VALIDATOR_H_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace video_player_linux {

// Result of validating or canonicalizing a caller-supplied argument.
template <typename T>
struct ValidationResult {
  bool ok = false;
  T value{};
  // Canonical VideoPlayerLinuxErrorCode wire value on failure.
  std::string error_code;
  // Non-empty human-readable diagnostic message on failure.
  std::string error_message;

  static ValidationResult<T> Ok(T val) {
    return ValidationResult<T>{true, std::move(val), {}, {}};
  }

  static ValidationResult<T> Error(std::string code, std::string message) {
    return ValidationResult<T>{false, T{}, std::move(code), std::move(message)};
  }
};

// Validates a media URI against the strict scheme allowlist:
// http, https, file, rtsp, rtmp.
// Rejects empty URIs, embedded NUL/control characters, CR/LF, missing hosts,
// and disallowed schemes (e.g., javascript:, data:, ftp:, content:).
ValidationResult<std::string> ValidateMediaUri(const std::string& uri);

// Resolves a 'file' source (either an existing file:// URI or an absolute
// filesystem path) into a validated, percent-encoded file:// URI.
ValidationResult<std::string> ResolveFileSourceToUri(
    const std::string& path_or_uri);

// Resolves a Flutter asset relative to `assets_dir` (e.g.
// `<exe_dir>/data/flutter_assets`) into a validated file:// URI.
// Rejects path traversal (`..`, `%2e%2e`), backslashes, NUL/control bytes,
// absolute asset paths, and symlink/canonical escapes outside `assets_dir`.
ValidationResult<std::string> ResolveAssetPathToUri(
    const std::string& assets_dir,
    const std::string& asset_path,
    const std::string& package_name = "");

// Validates and sanitizes HTTP headers intended for souphttpsrc.
// Rejects malformed RFC 7230 header names and any CR/LF/NUL injection in names
// or values.
ValidationResult<std::map<std::string, std::string>> SanitizeHttpHeaders(
    const std::vector<std::pair<std::string, std::string>>& headers);

// Validates volume is finite and within [0.0, 1.0].
ValidationResult<double> ValidateVolume(double volume);

// Validates playback speed is finite and strictly greater than 0.0.
ValidationResult<double> ValidatePlaybackSpeed(double speed);

// Validates seek position in milliseconds is >= 0 and safe to convert to
// GStreamer nanoseconds without signed 64-bit overflow.
ValidationResult<int64_t> ValidatePositionMs(int64_t position_ms);

// Validates a zero-based base-10 non-negative track identifier string.
ValidationResult<int> ValidateTrackId(const std::string& track_id);

// Extracts the lowercase URI scheme (e.g. "https") if present.
std::optional<std::string> ExtractUriScheme(const std::string& uri);

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_URI_VALIDATOR_H_
