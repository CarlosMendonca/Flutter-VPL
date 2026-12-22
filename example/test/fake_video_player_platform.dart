// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_linux_example/services/diagnostics_provider.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

/// Recorded state and controls for a single fake video player instance.
class FakePlayerRecord {
  /// Creates a [FakePlayerRecord].
  FakePlayerRecord({required this.id, required this.dataSource});

  /// Player identifier.
  final int id;

  /// Source used to create this player.
  final DataSource dataSource;

  /// Stream controller backing [VideoPlayerPlatform.videoEventsFor].
  // ignore: close_sinks
  final StreamController<VideoEvent> eventController =
      StreamController<VideoEvent>.broadcast();

  /// Whether playback is currently active.
  bool isPlaying = false;

  /// Whether looping is enabled.
  bool isLooping = false;

  /// Current volume (`0.0` - `1.0`).
  double volume = 1;

  /// Current playback speed.
  double playbackSpeed = 1;

  /// Current playback position.
  Duration position = Duration.zero;

  /// Whether [VideoPlayerPlatform.dispose] has been called for this player.
  bool isDisposed = false;

  /// All method calls recorded for this player.
  final List<String> calls = <String>[];
}

/// In-memory fake [VideoPlayerPlatform] for widget testing the example app.
class FakeVideoPlayerPlatform extends VideoPlayerPlatform {
  /// Creates a [FakeVideoPlayerPlatform].
  FakeVideoPlayerPlatform({
    this.initialDuration = const Duration(seconds: 120),
    this.initialSize = const Size(1280, 720),
    this.initialBuffered = const <DurationRange>[],
    this.errorOnNextCreate,
    this.errorOnNextEventStream,
    this.autoInitialize = true,
  });

  /// Duration emitted on automatic initialization.
  Duration initialDuration;

  /// Video frame size emitted on automatic initialization.
  Size initialSize;

  /// Optional buffered ranges emitted immediately after initialization.
  List<DurationRange> initialBuffered;

  /// If non-null, thrown by [createWithOptions] for the next created player.
  PlatformException? errorOnNextCreate;

  /// If non-null, added as an error on [videoEventsFor] instead of
  /// emitting an `initialized` event.
  PlatformException? errorOnNextEventStream;

  /// Whether [videoEventsFor] automatically emits an `initialized` event.
  bool autoInitialize;

  int _nextId = 1;

  /// All players created during the test keyed by player ID.
  final Map<int, FakePlayerRecord> players = <int, FakePlayerRecord>{};

  /// The most recently created player, or `null` if none has been created yet.
  FakePlayerRecord? get latestPlayer =>
      players.isEmpty ? null : players.values.last;

  /// Closes all open stream controllers.
  void closeAll() {
    for (final FakePlayerRecord record in players.values) {
      if (!record.eventController.isClosed) {
        unawaited(record.eventController.close());
      }
    }
  }

  @override
  Future<void> init() async {}

  @override
  Future<int?> createWithOptions(VideoCreationOptions options) async {
    final PlatformException? createError = errorOnNextCreate;
    if (createError != null) {
      errorOnNextCreate = null;
      throw createError;
    }
    final int id = _nextId++;
    players[id] = FakePlayerRecord(id: id, dataSource: options.dataSource);
    return id;
  }

  @override
  Stream<VideoEvent> videoEventsFor(int playerId) {
    final FakePlayerRecord record = players[playerId]!;
    final PlatformException? streamError = errorOnNextEventStream;
    if (streamError != null) {
      errorOnNextEventStream = null;
      scheduleMicrotask(() {
        if (!record.eventController.isClosed) {
          record.eventController.addError(streamError);
        }
      });
    } else if (autoInitialize) {
      scheduleMicrotask(() {
        if (!record.eventController.isClosed) {
          record.eventController.add(
            VideoEvent(
              eventType: VideoEventType.initialized,
              duration: initialDuration,
              size: initialSize,
            ),
          );
          if (initialBuffered.isNotEmpty) {
            record.eventController.add(
              VideoEvent(
                eventType: VideoEventType.bufferingUpdate,
                buffered: initialBuffered,
              ),
            );
          }
        }
      });
    }
    return record.eventController.stream;
  }

  @override
  Future<void> dispose(int playerId) async {
    final FakePlayerRecord? record = players[playerId];
    if (record != null) {
      record.isDisposed = true;
      record.calls.add('dispose');
      if (!record.eventController.isClosed) {
        await record.eventController.close();
      }
    }
  }

  @override
  Future<void> setLooping(int playerId, bool looping) async {
    final FakePlayerRecord record = players[playerId]!;
    record.isLooping = looping;
    record.calls.add('setLooping:$looping');
  }

  @override
  Future<void> play(int playerId) async {
    final FakePlayerRecord record = players[playerId]!;
    record.isPlaying = true;
    record.calls.add('play');
  }

  @override
  Future<void> pause(int playerId) async {
    final FakePlayerRecord record = players[playerId]!;
    record.isPlaying = false;
    record.calls.add('pause');
  }

  @override
  Future<void> setVolume(int playerId, double volume) async {
    final FakePlayerRecord record = players[playerId]!;
    record.volume = volume;
    record.calls.add('setVolume:${volume.toStringAsFixed(2)}');
  }

  @override
  Future<void> setPlaybackSpeed(int playerId, double speed) async {
    final FakePlayerRecord record = players[playerId]!;
    record.playbackSpeed = speed;
    record.calls.add('setPlaybackSpeed:${speed.toStringAsFixed(2)}');
  }

  @override
  Future<void> seekTo(int playerId, Duration position) async {
    final FakePlayerRecord record = players[playerId]!;
    record.position = position;
    record.calls.add('seekTo:${position.inMilliseconds}');
  }

  @override
  Future<Duration> getPosition(int playerId) async {
    return players[playerId]?.position ?? Duration.zero;
  }

  @override
  Widget buildViewWithOptions(VideoViewOptions options) {
    return SizedBox(
      key: ValueKey<String>('fake-video-view-${options.playerId}'),
      width: 320,
      height: 180,
    );
  }

  @override
  Future<void> setMixWithOthers(bool mixWithOthers) async {}

  @override
  Future<void> setAllowBackgroundPlayback(bool allowBackgroundPlayback) async {}
}

/// Fake [VideoDiagnosticsProvider] returning configurable diagnostics in tests.
class FakeDiagnosticsProvider implements VideoDiagnosticsProvider {
  /// Creates a [FakeDiagnosticsProvider].
  FakeDiagnosticsProvider({this.diagnostics});

  /// Diagnostics snapshot returned by [fetchDiagnostics].
  VideoPlayerLinuxDiagnostics? diagnostics;

  /// Number of times [fetchDiagnostics] has been invoked.
  int fetchCount = 0;

  final StreamController<LinuxRendererFallbackEvent> _fallbackController =
      StreamController<LinuxRendererFallbackEvent>.broadcast();

  /// Emits a live [LinuxRendererFallbackEvent] to active listeners.
  void emitRendererFallback(LinuxRendererFallbackEvent event) {
    if (!_fallbackController.isClosed) {
      _fallbackController.add(event);
    }
  }

  /// Closes the fallback stream controller.
  void close() {
    if (!_fallbackController.isClosed) {
      unawaited(_fallbackController.close());
    }
  }

  @override
  Future<VideoPlayerLinuxDiagnostics?> fetchDiagnostics(
    VideoPlayerController controller,
  ) async {
    fetchCount++;
    return diagnostics;
  }

  @override
  Stream<LinuxRendererFallbackEvent> watchRendererFallback(
    VideoPlayerController controller,
  ) {
    return _fallbackController.stream;
  }
}
