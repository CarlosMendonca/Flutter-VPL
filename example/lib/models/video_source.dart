// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:io';

/// Default open-source sample video URL used by the Network tab.
const String kDefaultNetworkVideoUrl =
    'https://flutter.github.io/assets-for-api-docs/assets/videos/bee.mp4';

/// Bundled sample video asset path declared in `pubspec.yaml`.
const String kBundledAssetPath = 'assets/sample.webm';

/// Supported video source tabs in the example app.
enum VideoSourceTab {
  /// Remote HTTP/HTTPS video stream.
  network('Network'),

  /// Local file on disk.
  file('Local File'),

  /// Bundled Flutter asset (`assets/sample.webm`).
  asset('Bundled Asset');

  const VideoSourceTab(this.label);

  /// User-facing label for this tab.
  final String label;
}

/// Validates a network video URL entered by the user.
///
/// Returns an error message string if invalid, or `null` if valid.
String? validateNetworkUrl(String rawUrl) {
  final String trimmed = rawUrl.trim();
  if (trimmed.isEmpty) {
    return 'Please enter a video URL.';
  }
  final Uri? uri = Uri.tryParse(trimmed);
  if (uri == null || !uri.hasScheme || !uri.hasAuthority) {
    return 'Enter a valid http:// or https:// URL.';
  }
  if (uri.scheme != 'http' && uri.scheme != 'https') {
    return 'Only http:// and https:// URLs are supported.';
  }
  return null;
}

/// Validates a local file path entered by the user.
///
/// Returns an error message string if invalid or missing, or `null` if valid.
String? validateLocalFilePath(
  String rawPath, {
  bool Function(String path)? fileExists,
}) {
  final String trimmed = rawPath.trim();
  if (trimmed.isEmpty) {
    return 'Please enter a local video file path.';
  }
  final bool exists = fileExists != null
      ? fileExists(trimmed)
      : File(trimmed).existsSync();
  if (!exists) {
    return 'File not found: $trimmed';
  }
  return null;
}
