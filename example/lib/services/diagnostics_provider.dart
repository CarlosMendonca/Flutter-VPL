// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/services.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

/// Interface for fetching Linux renderer and GStreamer diagnostics for a
/// [VideoPlayerController].
///
/// Injecting this interface keeps the example UI decoupled from internal plugin
/// implementation details and makes widget testing deterministic.
abstract interface class VideoDiagnosticsProvider {
  /// Fetches structured diagnostics for [controller], or returns `null` when
  /// diagnostics are unavailable.
  Future<VideoPlayerLinuxDiagnostics?> fetchDiagnostics(
    VideoPlayerController controller,
  );

  /// Streams runtime renderer fallback events for [controller], or an empty
  /// stream when the active platform does not emit Linux fallback events.
  Stream<LinuxRendererFallbackEvent> watchRendererFallback(
    VideoPlayerController controller,
  );
}

/// Default [VideoDiagnosticsProvider] that queries [VideoPlayerLinux] when the
/// Linux plugin is active.
final class LinuxVideoDiagnosticsProvider implements VideoDiagnosticsProvider {
  /// Creates a [LinuxVideoDiagnosticsProvider].
  const LinuxVideoDiagnosticsProvider();

  @override
  Future<VideoPlayerLinuxDiagnostics?> fetchDiagnostics(
    VideoPlayerController controller,
  ) async {
    if (!controller.value.isInitialized) {
      return null;
    }
    final VideoPlayerPlatform platform = VideoPlayerPlatform.instance;
    if (platform is! VideoPlayerLinux) {
      return null;
    }
    // ignore: invalid_use_of_visible_for_testing_member
    final int playerId = controller.playerId;
    if (playerId < 0) {
      return null;
    }
    try {
      return await platform.getDiagnostics(playerId);
    } on MissingPluginException {
      return platform.lastKnownDiagnosticsFor(playerId);
    } on PlatformException {
      return platform.lastKnownDiagnosticsFor(playerId);
    } on FormatException {
      return platform.lastKnownDiagnosticsFor(playerId);
    }
  }

  @override
  Stream<LinuxRendererFallbackEvent> watchRendererFallback(
    VideoPlayerController controller,
  ) {
    final VideoPlayerPlatform platform = VideoPlayerPlatform.instance;
    if (platform is! VideoPlayerLinux) {
      return const Stream<LinuxRendererFallbackEvent>.empty();
    }
    // ignore: invalid_use_of_visible_for_testing_member
    final int playerId = controller.playerId;
    if (playerId < 0) {
      return const Stream<LinuxRendererFallbackEvent>.empty();
    }
    return platform.rendererFallbackEventsFor(playerId);
  }
}
