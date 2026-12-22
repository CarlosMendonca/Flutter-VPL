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
  ///
  /// Handles both the native Linux plugin's distro-prefixed wire format
  /// (`"apt: ..."`, `"dnf: ..."`, `"pacman: ..."`, `"emerge: ..."`,
  /// `"nix: ..."`, `"flatpak: ..."`) and bare package names
  /// (e.g., `"gstreamer1.0-libav"`).
  List<DistroInstallHint> get distroInstallHints {
    final List<String> suggested = suggestedPackages;
    if (!isMissingCodec && suggested.isEmpty) {
      return const <DistroInstallHint>[];
    }

    final Map<String, Set<String>> distroPackages = <String, Set<String>>{};
    final List<String> barePackages = <String>[];

    for (final String rawEntry in suggested) {
      final String entry = rawEntry.trim();
      if (entry.isEmpty) {
        continue;
      }
      final int colonIndex = entry.indexOf(':');
      if (colonIndex > 0) {
        final String key = entry.substring(0, colonIndex).trim().toLowerCase();
        final String rest = entry.substring(colonIndex + 1).trim();
        if (rest.isNotEmpty) {
          final Set<String> tokens = distroPackages.putIfAbsent(
            key,
            () => <String>{},
          );
          for (final String token in rest.split(RegExp(r'\s+'))) {
            if (token.isNotEmpty) {
              tokens.add(token);
            }
          }
          continue;
        }
      }
      barePackages.add(entry);
    }

    if (distroPackages.isNotEmpty) {
      if (barePackages.isNotEmpty) {
        distroPackages
            .putIfAbsent('apt', () => <String>{})
            .addAll(barePackages);
      }
      return <DistroInstallHint>[
        for (final MapEntry<String, Set<String>> item in distroPackages.entries)
          _buildDistroHint(item.key, item.value.join(' ')),
      ];
    }

    final String aptPackages = barePackages.isNotEmpty
        ? barePackages.join(' ')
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
            'gstreamer1-plugin-libav',
      ),
      const DistroInstallHint(
        distro: 'Arch Linux',
        command:
            'sudo pacman -S gst-plugins-good gst-plugins-bad '
            'gst-plugins-ugly gst-libav',
      ),
      const DistroInstallHint(
        distro: 'Gentoo',
        command:
            'emerge --ask media-libs/gst-plugins-good '
            'media-libs/gst-plugins-bad media-libs/gst-plugins-ugly '
            'media-plugins/gst-plugins-libav',
      ),
      const DistroInstallHint(
        distro: 'NixOS',
        command:
            'Add gst_all_1.gst-plugins-good gst_all_1.gst-plugins-bad '
            'gst_all_1.gst-plugins-ugly gst_all_1.gst-libav to your Nix '
            'shell/environment (with GST_PLUGIN_SYSTEM_PATH_1_0)',
      ),
    ];
  }

  static DistroInstallHint _buildDistroHint(
    String managerKey,
    String packages,
  ) {
    return switch (managerKey) {
      'apt' => DistroInstallHint(
        distro: 'Debian / Ubuntu',
        command: 'sudo apt install $packages',
      ),
      'dnf' => DistroInstallHint(
        distro: 'Fedora',
        command: 'sudo dnf install $packages',
      ),
      'pacman' => DistroInstallHint(
        distro: 'Arch Linux',
        command: 'sudo pacman -S $packages',
      ),
      'emerge' => DistroInstallHint(
        distro: 'Gentoo',
        command: 'emerge --ask $packages',
      ),
      'nix' => DistroInstallHint(
        distro: 'NixOS',
        command:
            'Add $packages to your Nix shell/environment '
            '(with GST_PLUGIN_SYSTEM_PATH_1_0)',
      ),
      'flatpak' => DistroInstallHint(
        distro: 'Flatpak',
        command: 'flatpak install $packages',
      ),
      _ => DistroInstallHint(
        distro: managerKey,
        command: '$managerKey $packages',
      ),
    };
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
