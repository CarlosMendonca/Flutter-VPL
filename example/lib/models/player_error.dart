// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:video_player_linux/video_player_linux.dart';

/// Structured error state rendered by the example app's error banner.
@immutable
final class PlayerErrorInfo {
  /// Creates a [PlayerErrorInfo].
  const PlayerErrorInfo({
    required this.code,
    required this.message,
    this.details,
    this.missingCodec,
  });

  /// Creates a [PlayerErrorInfo] from a [PlatformException] thrown by the
  /// plugin or emitted on the video event stream.
  factory PlayerErrorInfo.fromPlatformException(PlatformException exception) {
    final MissingCodecException? parsedMissingCodec =
        MissingCodecException.tryParse(exception);
    final VideoPlayerLinuxErrorDetails? parsedDetails =
        tryParseLinuxErrorDetails(exception);
    final String? rawMessage = exception.message;
    final String message =
        parsedMissingCodec?.message ??
        ((rawMessage == null || rawMessage.trim().isEmpty)
            ? 'An unexpected playback error occurred (${exception.code}).'
            : rawMessage.trim());
    return PlayerErrorInfo(
      code: exception.code,
      message: message,
      details: parsedDetails,
      missingCodec: parsedMissingCodec,
    );
  }

  /// Creates a [PlayerErrorInfo] from an arbitrary thrown error object.
  factory PlayerErrorInfo.fromObject(Object error) {
    if (error is PlatformException) {
      return PlayerErrorInfo.fromPlatformException(error);
    }
    return PlayerErrorInfo(
      code: VideoPlayerLinuxErrorCode.playbackError,
      message: error.toString(),
    );
  }

  /// Creates a [PlayerErrorInfo] from `VideoPlayerValue.errorDescription`.
  factory PlayerErrorInfo.fromDescription(String description) {
    return PlayerErrorInfo(
      code: VideoPlayerLinuxErrorCode.playbackError,
      message: description,
    );
  }

  /// Canonical plugin error code (e.g., `missing_codec`, `network_error`).
  final String code;

  /// Human-readable error message.
  final String message;

  /// Optional structured Linux/GStreamer error details.
  final VideoPlayerLinuxErrorDetails? details;

  /// Parsed missing-codec exception when [isMissingCodec] is `true`.
  final MissingCodecException? missingCodec;

  /// Whether this error indicates missing GStreamer codec/demuxer plugins.
  bool get isMissingCodec =>
      missingCodec != null || code == VideoPlayerLinuxErrorCode.missingCodec;

  /// Missing GStreamer plugin descriptions reported by the native plugin.
  List<String> get missingPlugins =>
      missingCodec?.missingPlugins ??
      details?.missingPlugins ??
      const <String>[];

  /// Suggested Linux system packages reported by the native plugin.
  List<String> get suggestedPackages =>
      missingCodec?.suggestedPackages ??
      details?.suggestedPackages ??
      const <String>[];

  /// Actionable Linux distribution package install hints for missing codecs.
  List<DistroInstallHint> get distroInstallHints {
    final List<String> suggested = suggestedPackages;
    if (!isMissingCodec && suggested.isEmpty) {
      return const <DistroInstallHint>[];
    }

    final String aptPackages = suggested.isNotEmpty
        ? suggested.join(' ')
        : 'gstreamer1.0-plugins-good gstreamer1.0-plugins-bad '
              'gstreamer1.0-plugins-ugly gstreamer1.0-libav';

    return <DistroInstallHint>[
      DistroInstallHint(
        distro: 'Debian / Ubuntu',
        command: 'sudo apt install $aptPackages',
      ),
      const DistroInstallHint(
        distro: 'Fedora',
        command:
            'sudo dnf install gstreamer1-plugins-good '
            'gstreamer1-plugins-bad-free gstreamer1-plugins-ugly '
            'gstreamer1-libav',
      ),
      const DistroInstallHint(
        distro: 'Arch Linux',
        command:
            'sudo pacman -S gst-plugins-good gst-plugins-bad '
            'gst-plugins-ugly gst-libav',
      ),
    ];
  }
}

/// A distribution-specific install command suggestion for missing codecs.
@immutable
final class DistroInstallHint {
  /// Creates a [DistroInstallHint].
  const DistroInstallHint({required this.distro, required this.command});

  /// Distribution label (e.g., `'Debian / Ubuntu'`).
  final String distro;

  /// Shell command to install the missing GStreamer codec packages.
  final String command;
}
