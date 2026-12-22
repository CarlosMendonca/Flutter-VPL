// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "uri_validator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <limits>
#include <sstream>

#include "missing_plugin_parser.h"

namespace video_player_linux {
namespace {

constexpr int64_t kMaxPositionMs =
    std::numeric_limits<int64_t>::max() / 1'000'000;

bool ContainsControlOrNul(const std::string& s) {
  for (unsigned char c : s) {
    if (c < 0x20 || c == 0x7F) {
      return true;
    }
  }
  return false;
}

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool IsValidHeaderNameChar(unsigned char c) {
  // RFC 7230 token characters (tchar).
  if (std::isalnum(c)) {
    return true;
  }
  switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
      return true;
    default:
      return false;
  }
}

bool IsUnreservedPathChar(unsigned char c) {
  return std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' ||
         c == '/';
}

std::string PercentEncodePath(const std::string& path) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(path.size() + 16);
  for (unsigned char c : path) {
    if (IsUnreservedPathChar(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0F]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

// Decodes %XX sequences strictly for path-traversal inspection.
std::string PercentDecodeForCheck(const std::string& input) {
  auto hex_val = [](unsigned char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
  };
  std::string out;
  out.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    if (input[i] == '%' && i + 2 < input.size()) {
      const int hi = hex_val(static_cast<unsigned char>(input[i + 1]));
      const int lo = hex_val(static_cast<unsigned char>(input[i + 2]));
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(input[i]);
  }
  return out;
}

bool HasTraversalSegment(const std::string& raw_path) {
  const std::string decoded = PercentDecodeForCheck(raw_path);
  for (const std::string& candidate : {raw_path, decoded}) {
    if (ContainsControlOrNul(candidate)) {
      return true;
    }
    if (candidate.find('\\') != std::string::npos) {
      return true;
    }
    size_t start = 0;
    while (start <= candidate.size()) {
      size_t slash = candidate.find('/', start);
      if (slash == std::string::npos) {
        slash = candidate.size();
      }
      const std::string segment = candidate.substr(start, slash - start);
      if (segment == "..") {
        return true;
      }
      start = slash + 1;
    }
  }
  return false;
}

bool IsPathWithinRoot(const std::filesystem::path& root,
                      const std::filesystem::path& candidate) {
  auto root_it = root.begin();
  auto cand_it = candidate.begin();
  for (; root_it != root.end(); ++root_it, ++cand_it) {
    if (cand_it == candidate.end() || *root_it != *cand_it) {
      return false;
    }
  }
  // Candidate must be strictly inside root (not equal to root itself).
  return cand_it != candidate.end();
}

}  // namespace

std::optional<std::string> ExtractUriScheme(const std::string& uri) {
  const size_t colon = uri.find(':');
  if (colon == std::string::npos || colon == 0) {
    return std::nullopt;
  }
  if (!std::isalpha(static_cast<unsigned char>(uri[0]))) {
    return std::nullopt;
  }
  for (size_t i = 1; i < colon; ++i) {
    const unsigned char c = static_cast<unsigned char>(uri[i]);
    if (!std::isalnum(c) && c != '+' && c != '-' && c != '.') {
      return std::nullopt;
    }
  }
  return ToLowerAscii(uri.substr(0, colon));
}

ValidationResult<std::string> ValidateMediaUri(const std::string& uri) {
  if (uri.empty()) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument, "Media URI must not be empty.");
  }
  if (ContainsControlOrNul(uri)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Media URI contains disallowed control or NUL characters.");
  }

  const auto scheme = ExtractUriScheme(uri);
  if (!scheme.has_value()) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Media URI is missing a valid scheme.");
  }

  const bool is_network = (*scheme == "http" || *scheme == "https" ||
                           *scheme == "rtsp" || *scheme == "rtmp");
  const bool is_file = (*scheme == "file");
  if (!is_network && !is_file) {
    return ValidationResult<std::string>::Error(
        error_code::kUnsupportedSource,
        "Unsupported URI scheme '" + *scheme +
            "'. Allowed schemes: http, https, file, rtsp, rtmp.");
  }

  const size_t after_scheme = scheme->size() + 1;
  if (uri.compare(after_scheme, 2, "//") != 0) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Media URI must contain '://' after the scheme.");
  }

  const std::string remainder = uri.substr(after_scheme + 2);
  if (is_file) {
    if (remainder.empty()) {
      return ValidationResult<std::string>::Error(
          error_code::kInvalidArgument,
          "File URI must specify an absolute path (e.g. file:///path).");
    }
    // Accept file:///path or file://localhost/path.
    if (remainder[0] == '/') {
      if (remainder.size() < 2) {
        return ValidationResult<std::string>::Error(
            error_code::kInvalidArgument,
            "File URI path must not be empty.");
      }
      return ValidationResult<std::string>::Ok(uri);
    }
    if (remainder.rfind("localhost/", 0) == 0 && remainder.size() > 10) {
      return ValidationResult<std::string>::Ok(uri);
    }
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "File URI must use an absolute local path (file:///...).");
  }

  // Network schemes require a non-empty authority/host before any '/'.
  const size_t slash = remainder.find('/');
  const std::string authority =
      (slash == std::string::npos) ? remainder : remainder.substr(0, slash);
  if (authority.empty()) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Network URI is missing a host.");
  }
  return ValidationResult<std::string>::Ok(uri);
}

ValidationResult<std::string> ResolveFileSourceToUri(
    const std::string& path_or_uri) {
  if (path_or_uri.empty()) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument, "File path or URI must not be empty.");
  }
  if (ContainsControlOrNul(path_or_uri)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "File path contains disallowed control or NUL characters.");
  }

  const auto scheme = ExtractUriScheme(path_or_uri);
  if (scheme.has_value()) {
    if (*scheme != "file") {
      return ValidationResult<std::string>::Error(
          error_code::kInvalidArgument,
          "File data source requires a local path or file:// URI, got scheme '" +
              *scheme + "'.");
    }
    return ValidateMediaUri(path_or_uri);
  }

  if (path_or_uri[0] != '/') {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "File path must be absolute or a file:// URI.");
  }

  const std::string encoded_uri = "file://" + PercentEncodePath(path_or_uri);
  return ValidateMediaUri(encoded_uri);
}

ValidationResult<std::string> ResolveAssetPathToUri(
    const std::string& assets_dir,
    const std::string& asset_path,
    const std::string& package_name) {
  if (assets_dir.empty() || assets_dir[0] != '/' ||
      ContainsControlOrNul(assets_dir)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Invalid Flutter assets directory path.");
  }
  if (asset_path.empty()) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument, "Asset path must not be empty.");
  }
  if (ContainsControlOrNul(asset_path) || ContainsControlOrNul(package_name)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Asset path or package name contains control or NUL characters.");
  }
  if (asset_path[0] == '/' || asset_path[0] == '\\') {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Asset path must be relative to the Flutter assets directory.");
  }
  if (HasTraversalSegment(asset_path)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Asset path must not contain path traversal segments.");
  }

  std::string relative_asset = asset_path;
  if (!package_name.empty()) {
    if (package_name.find('/') != std::string::npos ||
        package_name.find('\\') != std::string::npos ||
        HasTraversalSegment(package_name) || package_name == ".") {
      return ValidationResult<std::string>::Error(
          error_code::kInvalidArgument,
          "Invalid package name for Flutter asset.");
    }
    const std::string prefix = "packages/" + package_name + "/";
    if (relative_asset.rfind(prefix, 0) != 0) {
      relative_asset = prefix + relative_asset;
    }
  }

  namespace fs = std::filesystem;
  const fs::path root_lexical = fs::path(assets_dir).lexically_normal();
  const fs::path target_lexical =
      (root_lexical / fs::path(relative_asset)).lexically_normal();
  if (!IsPathWithinRoot(root_lexical, target_lexical)) {
    return ValidationResult<std::string>::Error(
        error_code::kInvalidArgument,
        "Resolved asset path escapes the Flutter assets directory.");
  }

  // If the assets directory exists on disk, also resolve symlinks via
  // weakly_canonical to prevent symlink-based directory escapes.
  std::error_code ec;
  if (fs::exists(root_lexical, ec) && !ec) {
    const fs::path root_canonical = fs::weakly_canonical(root_lexical, ec);
    if (ec) {
      return ValidationResult<std::string>::Error(
          error_code::kInvalidArgument,
          "Failed to canonicalize Flutter assets directory.");
    }
    const fs::path target_canonical =
        fs::weakly_canonical(target_lexical, ec);
    if (ec || !IsPathWithinRoot(root_canonical, target_canonical)) {
      return ValidationResult<std::string>::Error(
          error_code::kInvalidArgument,
          "Canonical asset path escapes the Flutter assets directory.");
    }
    return ResolveFileSourceToUri(target_canonical.string());
  }

  return ResolveFileSourceToUri(target_lexical.string());
}

ValidationResult<std::map<std::string, std::string>> SanitizeHttpHeaders(
    const std::vector<std::pair<std::string, std::string>>& headers) {
  std::map<std::string, std::string> sanitized;
  for (const auto& [name, value] : headers) {
    if (name.empty()) {
      return ValidationResult<std::map<std::string, std::string>>::Error(
          error_code::kInvalidArgument, "HTTP header name must not be empty.");
    }
    for (unsigned char c : name) {
      if (!IsValidHeaderNameChar(c)) {
        return ValidationResult<std::map<std::string, std::string>>::Error(
            error_code::kInvalidArgument,
            "HTTP header name contains invalid characters.");
      }
    }
    for (unsigned char c : value) {
      if (c == '\r' || c == '\n' || c == '\0' || (c < 0x20 && c != '\t') ||
          c == 0x7F) {
        return ValidationResult<std::map<std::string, std::string>>::Error(
            error_code::kInvalidArgument,
            "HTTP header value contains disallowed control or CRLF characters.");
      }
    }
    sanitized[name] = value;
  }
  return ValidationResult<std::map<std::string, std::string>>::Ok(
      std::move(sanitized));
}

ValidationResult<double> ValidateVolume(double volume) {
  if (!std::isfinite(volume) || volume < 0.0 || volume > 1.0) {
    return ValidationResult<double>::Error(
        error_code::kInvalidArgument,
        "Volume must be a finite number between 0.0 and 1.0.");
  }
  return ValidationResult<double>::Ok(volume);
}

ValidationResult<double> ValidatePlaybackSpeed(double speed) {
  if (!std::isfinite(speed) || speed <= 0.0) {
    return ValidationResult<double>::Error(
        error_code::kInvalidArgument,
        "Playback speed must be a finite number greater than 0.0.");
  }
  return ValidationResult<double>::Ok(speed);
}

ValidationResult<int64_t> ValidatePositionMs(int64_t position_ms) {
  if (position_ms < 0 || position_ms > kMaxPositionMs) {
    return ValidationResult<int64_t>::Error(
        error_code::kInvalidArgument,
        "Seek position must be >= 0 and within valid GStreamer timestamp range.");
  }
  return ValidationResult<int64_t>::Ok(position_ms);
}

ValidationResult<int> ValidateTrackId(const std::string& track_id) {
  if (track_id.empty()) {
    return ValidationResult<int>::Error(
        error_code::kInvalidArgument, "Track ID must not be empty.");
  }
  int64_t parsed = 0;
  for (unsigned char c : track_id) {
    if (!std::isdigit(c)) {
      return ValidationResult<int>::Error(
          error_code::kInvalidArgument,
          "Track ID must be a zero-based non-negative base-10 integer string.");
    }
    parsed = parsed * 10 + (c - '0');
    if (parsed > std::numeric_limits<int>::max()) {
      return ValidationResult<int>::Error(
          error_code::kInvalidArgument, "Track ID integer value overflows int.");
    }
  }
  return ValidationResult<int>::Ok(static_cast<int>(parsed));
}

}  // namespace video_player_linux
