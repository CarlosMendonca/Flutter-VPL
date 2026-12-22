// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'errors.dart';
import 'input_validation.dart';
import 'messages.dart';

Stream<Object?> _defaultEventStreamFactory(int playerId) {
  return EventChannel(
    VideoPlayerLinuxChannels.eventsForPlayer(playerId),
  ).receiveBroadcastStream();
}

/// Linux implementation of [VideoPlayerPlatform] backed by GStreamer.
///
/// Supports hardware-accelerated OpenGL textures (`FlTextureGL`) with automatic
/// fallback to software pixel-buffer textures (`FlPixelBufferTexture`), plus
/// structured diagnostics and missing-codec reporting.
class VideoPlayerLinux extends VideoPlayerPlatform {
  /// Creates a [VideoPlayerLinux] platform implementation instance.
  ///
  /// The [controlChannel] and [eventStreamFactory] parameters are provided for
  /// testing and default to the production platform channels.
  VideoPlayerLinux({
    @visibleForTesting MethodChannel? controlChannel,
    @visibleForTesting
    Stream<Object?> Function(int playerId)? eventStreamFactory,
  }) : _controlChannel =
           controlChannel ??
           const MethodChannel(VideoPlayerLinuxChannels.control),
       _eventStreamFactory = eventStreamFactory ?? _defaultEventStreamFactory;

  final MethodChannel _controlChannel;
  final Stream<Object?> Function(int playerId) _eventStreamFactory;

  final Map<int, int> _textureIds = <int, int>{};
  final Map<int, VideoPlayerLinuxDiagnostics> _lastDiagnostics =
      <int, VideoPlayerLinuxDiagnostics>{};
  final Map<int, StreamController<LinuxRendererFallbackEvent>>
  _fallbackControllers = <int, StreamController<LinuxRendererFallbackEvent>>{};

  /// Registers this class as the default instance of [VideoPlayerPlatform].
  static void registerWith() {
    VideoPlayerPlatform.instance = VideoPlayerLinux();
  }

  @override
  Future<void> init() async {
    _textureIds.clear();
    _lastDiagnostics.clear();
    final List<StreamController<LinuxRendererFallbackEvent>> controllers =
        _fallbackControllers.values.toList();
    _fallbackControllers.clear();
    for (final StreamController<LinuxRendererFallbackEvent> controller
        in controllers) {
      await controller.close();
    }
    await _controlChannel.invokeMethod<void>(VideoPlayerLinuxMethods.init);
  }

  @override
  Future<void> dispose(int playerId) async {
    _textureIds.remove(playerId);
    _lastDiagnostics.remove(playerId);
    final StreamController<LinuxRendererFallbackEvent>? controller =
        _fallbackControllers.remove(playerId);
    await controller?.close();
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.dispose,
      <String, Object?>{'playerId': playerId},
    );
  }

  @override
  // ignore: deprecated_member_use
  Future<int?> create(DataSource dataSource) {
    return createWithOptions(
      VideoCreationOptions(
        dataSource: dataSource,
        viewType: VideoViewType.textureView,
      ),
    );
  }

  @override
  Future<int?> createWithOptions(VideoCreationOptions options) async {
    final CreatePlayerRequest request = validateAndBuildCreateRequest(options);
    final Map<Object?, Object?>? rawResponse = await _controlChannel
        .invokeMapMethod<Object?, Object?>(
          VideoPlayerLinuxMethods.create,
          request.toMap(),
        );
    if (rawResponse == null) {
      throw PlatformException(
        code: VideoPlayerLinuxErrorCode.playbackError,
        message: 'Native create returned null.',
      );
    }
    final CreatePlayerResponse response = CreatePlayerResponse.fromMap(
      rawResponse,
    );
    _textureIds[response.playerId] = response.textureId;
    return response.playerId;
  }

  @override
  Stream<VideoEvent> videoEventsFor(int playerId) {
    return _eventStreamFactory(playerId).transform(
      StreamTransformer<Object?, VideoEvent>.fromHandlers(
        handleData: (Object? rawEvent, EventSink<VideoEvent> sink) {
          if (rawEvent is! Map<Object?, Object?>) {
            sink.add(VideoEvent(eventType: VideoEventType.unknown));
            return;
          }
          final LinuxVideoEvent event = LinuxVideoEvent.fromMap(rawEvent);
          switch (event) {
            case LinuxInitializedEvent():
              _updateDiagnosticsFromInitialized(playerId, event);
              sink.add(
                VideoEvent(
                  eventType: VideoEventType.initialized,
                  duration: event.duration,
                  size: Size(event.width.toDouble(), event.height.toDouble()),
                  rotationCorrection: event.rotationCorrection,
                ),
              );
            case LinuxCompletedEvent():
              sink.add(VideoEvent(eventType: VideoEventType.completed));
            case LinuxBufferingStartEvent():
              sink.add(VideoEvent(eventType: VideoEventType.bufferingStart));
            case LinuxBufferingEndEvent():
              sink.add(VideoEvent(eventType: VideoEventType.bufferingEnd));
            case LinuxBufferingUpdateEvent():
              sink.add(
                VideoEvent(
                  eventType: VideoEventType.bufferingUpdate,
                  buffered: event.buffered,
                ),
              );
            case LinuxIsPlayingStateUpdateEvent():
              sink.add(
                VideoEvent(
                  eventType: VideoEventType.isPlayingStateUpdate,
                  isPlaying: event.isPlaying,
                ),
              );
            case LinuxRendererFallbackEvent():
              _handleRendererFallback(playerId, event);
            case LinuxUnknownEvent():
              sink.add(VideoEvent(eventType: VideoEventType.unknown));
          }
        },
        handleError:
            (Object error, StackTrace stackTrace, EventSink<VideoEvent> sink) {
              if (error is PlatformException) {
                sink.addError(normalizePlatformException(error), stackTrace);
              } else {
                sink.addError(error, stackTrace);
              }
            },
      ),
    );
  }

  @override
  Future<void> setLooping(int playerId, bool looping) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setLooping,
      <String, Object?>{'playerId': playerId, 'looping': looping},
    );
  }

  @override
  Future<void> play(int playerId) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.play,
      <String, Object?>{'playerId': playerId},
    );
  }

  @override
  Future<void> pause(int playerId) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.pause,
      <String, Object?>{'playerId': playerId},
    );
  }

  @override
  Future<void> setVolume(int playerId, double volume) async {
    validateVolume(volume);
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setVolume,
      <String, Object?>{'playerId': playerId, 'volume': volume},
    );
  }

  @override
  Future<void> setPlaybackSpeed(int playerId, double speed) async {
    validatePlaybackSpeed(speed);
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setPlaybackSpeed,
      <String, Object?>{'playerId': playerId, 'speed': speed},
    );
  }

  @override
  Future<void> seekTo(int playerId, Duration position) async {
    validateSeekPosition(position);
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.seekTo,
      <String, Object?>{
        'playerId': playerId,
        'positionMs': position.inMilliseconds,
      },
    );
  }

  @override
  Future<Duration> getPosition(int playerId) async {
    final int? positionMs = await _controlChannel.invokeMethod<int>(
      VideoPlayerLinuxMethods.getPosition,
      <String, Object?>{'playerId': playerId},
    );
    if (positionMs == null || positionMs < 0) {
      return Duration.zero;
    }
    return Duration(milliseconds: positionMs);
  }

  @override
  // ignore: deprecated_member_use
  Widget buildView(int playerId) {
    return buildViewWithOptions(VideoViewOptions(playerId: playerId));
  }

  @override
  Widget buildViewWithOptions(VideoViewOptions options) {
    final int? textureId = _textureIds[options.playerId];
    if (textureId == null) {
      throw StateError('No active player with ID ${options.playerId}.');
    }
    return Texture(textureId: textureId);
  }

  @override
  Future<void> setMixWithOthers(bool mixWithOthers) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setMixWithOthers,
      <String, Object?>{'mixWithOthers': mixWithOthers},
    );
  }

  @override
  Future<void> setAllowBackgroundPlayback(bool allowBackgroundPlayback) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setAllowBackgroundPlayback,
      <String, Object?>{'allowBackgroundPlayback': allowBackgroundPlayback},
    );
  }

  @override
  Future<void> setPreventsDisplaySleepDuringVideoPlayback(
    int playerId,
    bool preventsDisplaySleepDuringVideoPlayback,
  ) {
    return _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.setPreventsDisplaySleep,
      <String, Object?>{
        'playerId': playerId,
        'preventsDisplaySleep': preventsDisplaySleepDuringVideoPlayback,
      },
    );
  }

  @override
  Future<List<VideoAudioTrack>> getAudioTracks(int playerId) async {
    final List<Object?>? rawTracks = await _controlChannel
        .invokeListMethod<Object?>(
          VideoPlayerLinuxMethods.getAudioTracks,
          <String, Object?>{'playerId': playerId},
        );
    return parseNativeAudioTracks(rawTracks);
  }

  @override
  Future<void> selectAudioTrack(int playerId, String trackId) async {
    validateTrackId(trackId);
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.selectAudioTrack,
      <String, Object?>{'playerId': playerId, 'trackId': trackId},
    );
  }

  @override
  bool isAudioTrackSupportAvailable() => true;

  @override
  Future<List<VideoTrack>> getVideoTracks(int playerId) async {
    final List<Object?>? rawTracks = await _controlChannel
        .invokeListMethod<Object?>(
          VideoPlayerLinuxMethods.getVideoTracks,
          <String, Object?>{'playerId': playerId},
        );
    return parseNativeVideoTracks(rawTracks);
  }

  @override
  Future<void> selectVideoTrack(int playerId, VideoTrack? track) async {
    if (track != null) {
      validateTrackId(track.id);
    }
    await _controlChannel.invokeMethod<void>(
      VideoPlayerLinuxMethods.selectVideoTrack,
      <String, Object?>{'playerId': playerId, 'trackId': track?.id},
    );
  }

  @override
  bool isVideoTrackSupportAvailable() => true;

  /// Queries live renderer and GStreamer diagnostics for [playerId] from the
  /// native Linux plugin and updates [lastKnownDiagnosticsFor].
  Future<VideoPlayerLinuxDiagnostics> getDiagnostics(int playerId) async {
    final Map<Object?, Object?>? rawMap = await _controlChannel
        .invokeMapMethod<Object?, Object?>(
          VideoPlayerLinuxMethods.getDiagnostics,
          <String, Object?>{'playerId': playerId},
        );
    if (rawMap == null) {
      throw PlatformException(
        code: VideoPlayerLinuxErrorCode.invalidPlayerId,
        message: 'Native getDiagnostics returned null for player $playerId.',
      );
    }
    final VideoPlayerLinuxDiagnostics diagnostics =
        VideoPlayerLinuxDiagnostics.fromMap(rawMap);
    _lastDiagnostics[playerId] = diagnostics;
    return diagnostics;
  }

  /// Returns the most recently observed diagnostics snapshot for [playerId]
  /// (populated from `initialized`, `rendererFallback`, or [getDiagnostics]),
  /// or `null` if none has been received yet.
  VideoPlayerLinuxDiagnostics? lastKnownDiagnosticsFor(int playerId) {
    return _lastDiagnostics[playerId];
  }

  /// Returns a broadcast stream of [LinuxRendererFallbackEvent] notifications
  /// for [playerId] without disrupting the [VideoPlayerPlatform.videoEventsFor]
  /// stream.
  Stream<LinuxRendererFallbackEvent> rendererFallbackEventsFor(int playerId) {
    return _fallbackControllers
        .putIfAbsent(
          playerId,
          StreamController<LinuxRendererFallbackEvent>.broadcast,
        )
        .stream;
  }

  void _updateDiagnosticsFromInitialized(
    int playerId,
    LinuxInitializedEvent event,
  ) {
    final VideoPlayerLinuxDiagnostics? previous = _lastDiagnostics[playerId];
    _lastDiagnostics[playerId] = VideoPlayerLinuxDiagnostics(
      playerId: playerId,
      textureId: _textureIds[playerId] ?? previous?.textureId ?? playerId,
      rendererType: event.rendererType,
      fallbackReason: event.fallbackReason ?? previous?.fallbackReason,
      gstreamerVersion: previous?.gstreamerVersion,
      videoCodec: event.videoCodec,
      audioCodec: event.audioCodec,
      isLive: event.isLive,
      hardwareAccelerated: event.hardwareAccelerated,
    );
  }

  void _handleRendererFallback(int playerId, LinuxRendererFallbackEvent event) {
    final VideoPlayerLinuxDiagnostics? previous = _lastDiagnostics[playerId];
    _lastDiagnostics[playerId] = VideoPlayerLinuxDiagnostics(
      playerId: playerId,
      textureId: _textureIds[playerId] ?? previous?.textureId ?? playerId,
      rendererType: event.toRenderer,
      fallbackReason: event.reason,
      gstreamerVersion: previous?.gstreamerVersion,
      videoCodec: previous?.videoCodec,
      audioCodec: previous?.audioCodec,
      isLive: previous?.isLive ?? false,
      hardwareAccelerated: previous?.hardwareAccelerated ?? false,
    );
    if (_fallbackControllers[playerId]?.isClosed == false) {
      _fallbackControllers[playerId]?.add(event);
    }
  }
}
