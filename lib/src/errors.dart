// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import 'messages.dart';

/// Structured representation of a [VideoPlayerLinuxErrorCode.missingCodec]
/// error emitted by GStreamer on Linux.
///
/// Use [MissingCodecException.tryParse] to inspect a [PlatformException]
/// caught from `VideoPlayerController.initialize()` or playback errors and
/// surface actionable codec installation instructions to Linux users.
@immutable
final class MissingCodecException implements Exception {
  /// Creates a [MissingCodecException].
  const MissingCodecException({
    required this.message,
    this.missingPlugins = const <String>[],
    this.suggestedPackages = const <String>[],
    this.sourceUri,
    this.debugInfo,
    this.cause,
  });

  /// Parses [error] if it is a [PlatformException] with code
  /// [VideoPlayerLinuxErrorCode.missingCodec]; returns `null` otherwise.
  static MissingCodecException? tryParse(Object error) {
    if (error is! PlatformException ||
        error.code != VideoPlayerLinuxErrorCode.missingCodec) {
      return null;
    }
    final VideoPlayerLinuxErrorDetails? details =
        VideoPlayerLinuxErrorDetails.tryFromObject(error.details);
    return MissingCodecException(
      message: (error.message != null && error.message!.isNotEmpty)
          ? error.message!
          : 'A required GStreamer codec plugin is not installed.',
      missingPlugins: details?.missingPlugins ?? const <String>[],
      suggestedPackages: details?.suggestedPackages ?? const <String>[],
      sourceUri: details?.sourceUri,
      debugInfo: details?.debugInfo,
      cause: error,
    );
  }

  /// Human-readable error description.
  final String message;

  /// Missing GStreamer plugin descriptions reported by `gst-pbutils`.
  final List<String> missingPlugins;

  /// Suggested Linux system packages to install (e.g., `gstreamer1.0-libav`).
  final List<String> suggestedPackages;

  /// Media source URI that triggered the missing-codec error, if known.
  final String? sourceUri;

  /// Raw GStreamer debug string, if available.
  final String? debugInfo;

  /// Original [PlatformException], if parsed from one.
  final PlatformException? cause;

  /// Returns a human-readable package installation hint derived from
  /// [suggestedPackages] (supporting both distro-prefixed entries such as
  /// `'apt: ...'`, `'dnf: ...'`, `'pacman: ...'`, `'emerge: ...'`,
  /// `'nix: ...'`, `'flatpak: ...'` and bare package names), or a general
  /// GStreamer plugins guidance message if empty.
  String get installHint {
    if (suggestedPackages.isEmpty) {
      return 'Install GStreamer codec plugin packages (such as '
          'gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, '
          'gstreamer1.0-plugins-ugly, and gstreamer1.0-libav).';
    }

    final formattedCommands = <String>[];
    final barePackages = <String>[];

    for (final String rawEntry in suggestedPackages) {
      final String entry = rawEntry.trim();
      if (entry.isEmpty) {
        continue;
      }
      final int colonIndex = entry.indexOf(':');
      if (colonIndex > 0) {
        final String prefix = entry
            .substring(0, colonIndex)
            .trim()
            .toLowerCase();
        final String payload = entry.substring(colonIndex + 1).trim();
        if (payload.isEmpty) {
          continue;
        }
        switch (prefix) {
          case 'apt':
            formattedCommands.add('sudo apt install $payload');
          case 'dnf':
            formattedCommands.add('sudo dnf install $payload');
          case 'pacman':
            formattedCommands.add('sudo pacman -S $payload');
          case 'emerge':
            formattedCommands.add('emerge --ask $payload');
          case 'nix':
            formattedCommands.add(
              'NixOS: add $payload to your Nix shell/environment and '
              'expose plugins via GST_PLUGIN_SYSTEM_PATH_1_0',
            );
          case 'flatpak':
            formattedCommands.add('flatpak install $payload');
          default:
            formattedCommands.add(entry);
        }
      } else {
        barePackages.add(entry);
      }
    }

    if (barePackages.isNotEmpty) {
      formattedCommands.add('sudo apt install ${barePackages.join(' ')}');
    }

    if (formattedCommands.isEmpty) {
      return 'Install GStreamer codec plugin packages (such as '
          'gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, '
          'gstreamer1.0-plugins-ugly, and gstreamer1.0-libav).';
    }

    return 'Install the required GStreamer codec packages '
        '(${formattedCommands.join('; ')}).';
  }

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is MissingCodecException &&
            message == other.message &&
            listEquals(missingPlugins, other.missingPlugins) &&
            listEquals(suggestedPackages, other.suggestedPackages) &&
            sourceUri == other.sourceUri &&
            debugInfo == other.debugInfo;
  }

  @override
  int get hashCode => Object.hash(
    message,
    Object.hashAll(missingPlugins),
    Object.hashAll(suggestedPackages),
    sourceUri,
    debugInfo,
  );

  @override
  String toString() {
    final buffer = StringBuffer('MissingCodecException: $message');
    if (missingPlugins.isNotEmpty) {
      buffer.write(' (missing: ${missingPlugins.join(', ')})');
    }
    if (suggestedPackages.isNotEmpty) {
      buffer.write(' [$installHint]');
    }
    return buffer.toString();
  }
}

/// Extracts [VideoPlayerLinuxErrorDetails] from a [PlatformException] emitted
/// by `video_player_linux`, or returns `null` if unavailable.
VideoPlayerLinuxErrorDetails? tryParseLinuxErrorDetails(Object error) {
  if (error is! PlatformException) {
    return null;
  }
  return VideoPlayerLinuxErrorDetails.tryFromObject(error.details);
}

/// Returns `true` if [error] is a [PlatformException] indicating a missing
/// GStreamer codec plugin ([VideoPlayerLinuxErrorCode.missingCodec]).
bool isMissingCodecError(Object error) {
  return error is PlatformException &&
      error.code == VideoPlayerLinuxErrorCode.missingCodec;
}

/// Returns `true` if [error] is a [PlatformException] indicating that both
/// OpenGL texture and software pixel-buffer renderers failed
/// ([VideoPlayerLinuxErrorCode.rendererFallbackFailed]).
bool isRendererFallbackFailedError(Object error) {
  return error is PlatformException &&
      error.code == VideoPlayerLinuxErrorCode.rendererFallbackFailed;
}

/// Ensures [error] has a non-null, non-empty `message` so `VideoPlayerController`
/// (which dereferences `e.message!`) never throws a null-check error.
PlatformException normalizePlatformException(PlatformException error) {
  if (error.message != null && error.message!.isNotEmpty) {
    return error;
  }
  return PlatformException(
    code: error.code,
    message: 'Video player error (${error.code})',
    details: error.details,
    stacktrace: error.stacktrace,
  );
}
