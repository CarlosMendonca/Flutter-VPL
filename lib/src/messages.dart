// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

/// Channel names for Dart <-> Linux native communication.
///
/// Both channels use `StandardMethodCodec` (`FlStandardMethodCodec` on Linux).
abstract final class VideoPlayerLinuxChannels {
  /// The control `MethodChannel` used for lifecycle and playback commands.
  static const String control = 'plugins.flutter.io/video_player_linux';

  /// The prefix for per-player `EventChannel` streams.
  static const String eventPrefix =
      'plugins.flutter.io/video_player_linux/videoEvents';

  /// Returns the `EventChannel` name for [playerId].
  ///
  /// The native plugin registers this channel before `create` resolves and
  /// buffers any events/errors produced prior to Dart subscription, flushing
  /// them in FIFO order when Dart begins listening.
  static String eventsForPlayer(int playerId) => '$eventPrefix$playerId';
}

/// Method names invoked on [VideoPlayerLinuxChannels.control].
abstract final class VideoPlayerLinuxMethods {
  /// Initializes GStreamer and disposes all active players (hot restart safe).
  ///
  /// Args: `null`. Returns: `null`.
  static const String init = 'init';

  /// Creates a player instance and registers its Flutter texture and event
  /// channel.
  ///
  /// Args: [CreatePlayerRequest.toMap].
  /// Returns: `Map<String, Object?>` decoded by [CreatePlayerResponse.fromMap].
  static const String create = 'create';

  /// Disposes a single player instance and releases all native resources.
  ///
  /// Args: `{'playerId': int}`. Returns: `null`.
  static const String dispose = 'dispose';

  /// Enables or disables seamless looping for a player.
  ///
  /// Args: `{'playerId': int, 'looping': bool}`. Returns: `null`.
  static const String setLooping = 'setLooping';

  /// Starts or resumes playback.
  ///
  /// Args: `{'playerId': int}`. Returns: `null`.
  static const String play = 'play';

  /// Pauses playback.
  ///
  /// Args: `{'playerId': int}`. Returns: `null`.
  static const String pause = 'pause';

  /// Sets audio volume in `[0.0, 1.0]`.
  ///
  /// Args: `{'playerId': int, 'volume': double}`. Returns: `null`.
  static const String setVolume = 'setVolume';

  /// Sets playback speed (`> 0.0`).
  ///
  /// Args: `{'playerId': int, 'speed': double}`. Returns: `null`.
  static const String setPlaybackSpeed = 'setPlaybackSpeed';

  /// Seeks to a position in milliseconds.
  ///
  /// Args: `{'playerId': int, 'positionMs': int}`. Returns: `null`.
  static const String seekTo = 'seekTo';

  /// Queries the current playback position in milliseconds.
  ///
  /// Args: `{'playerId': int}`. Returns: `int` (milliseconds, `>= 0`).
  static const String getPosition = 'getPosition';

  /// Configures audio mixing preference (best-effort no-op on desktop Linux).
  ///
  /// Args: `{'mixWithOthers': bool}`. Returns: `null`.
  static const String setMixWithOthers = 'setMixWithOthers';

  /// Configures background playback preference.
  ///
  /// Args: `{'allowBackgroundPlayback': bool}`. Returns: `null`.
  static const String setAllowBackgroundPlayback = 'setAllowBackgroundPlayback';

  /// Configures display sleep inhibition while playing.
  ///
  /// Args: `{'playerId': int, 'preventsDisplaySleep': bool}`. Returns: `null`.
  static const String setPreventsDisplaySleep = 'setPreventsDisplaySleep';

  /// Queries available audio tracks for a player.
  ///
  /// Args: `{'playerId': int}`.
  /// Returns: `List<Map<String, Object?>>` parsed by [parseNativeAudioTracks].
  static const String getAudioTracks = 'getAudioTracks';

  /// Selects an audio track by its zero-based decimal string ID.
  ///
  /// Args: `{'playerId': int, 'trackId': String}`. Returns: `null`.
  static const String selectAudioTrack = 'selectAudioTrack';

  /// Queries available video tracks for a player.
  ///
  /// Args: `{'playerId': int}`.
  /// Returns: `List<Map<String, Object?>>` parsed by [parseNativeVideoTracks].
  static const String getVideoTracks = 'getVideoTracks';

  /// Selects a video track by its zero-based decimal string ID, or `null` for
  /// automatic selection.
  ///
  /// Args: `{'playerId': int, 'trackId': String?}`. Returns: `null`.
  static const String selectVideoTrack = 'selectVideoTrack';

  /// Queries structured renderer and GStreamer diagnostic metadata for a
  /// player.
  ///
  /// Args: `{'playerId': int}`.
  /// Returns: `Map<String, Object?>` decoded by
  /// [VideoPlayerLinuxDiagnostics.fromMap].
  static const String getDiagnostics = 'getDiagnostics';
}

/// Canonical structured `PlatformException.code` values emitted by the Linux
/// plugin over both the control `MethodChannel` and per-player `EventChannel`.
abstract final class VideoPlayerLinuxErrorCode {
  /// A required GStreamer demuxer, parser, or decoder plugin is missing.
  ///
  /// `PlatformException.details` includes `missingPlugins` and actionable
  /// `suggestedPackages` hints when available.
  static const String missingCodec = 'missing_codec';

  /// Primary OpenGL texture rendering failed and fallback pixel-buffer
  /// rendering also failed to initialize.
  static const String rendererFallbackFailed = 'renderer_fallback_failed';

  /// GStreamer itself failed to initialize or core elements (`playbin`,
  /// `appsink`) could not be constructed.
  static const String gstreamerInitFailed = 'gstreamer_init_failed';

  /// The requested local file, Flutter asset, or remote resource was not found
  /// or could not be opened for reading.
  static const String sourceNotFound = 'source_not_found';

  /// A network transport, DNS, TLS, timeout, or HTTP error occurred.
  static const String networkError = 'network_error';

  /// Media demuxing, container parsing, or frame decoding failed.
  static const String decodeError = 'decode_error';

  /// The requested [DataSourceType] (e.g., `contentUri`) or URI is unsupported
  /// on Linux.
  static const String unsupportedSource = 'unsupported_source';

  /// A command referenced an unknown or already-disposed `playerId`.
  static const String invalidPlayerId = 'invalid_player_id';

  /// One or more method arguments were missing, malformed, or out of range.
  static const String invalidArgument = 'invalid_argument';

  /// A general GStreamer pipeline or state-transition error occurred.
  static const String playbackError = 'playback_error';
}

/// The native Flutter texture rendering backend active for a player instance.
enum VideoPlayerLinuxRendererType {
  /// Hardware/OpenGL texture path backed by `FlTextureGL` (`glsinkbin` /
  /// GStreamer GL memory or zero-copy texture upload).
  glTexture('gl_texture'),

  /// Software pixel-buffer fallback path backed by `FlPixelBufferTexture`
  /// (`appsink` with RGBA/BGRA frames).
  pixelBuffer('pixel_buffer'),

  /// An unrecognized renderer identifier reported by native code.
  unknown('unknown');

  const VideoPlayerLinuxRendererType(this.wireValue);

  /// The string representation sent over platform channels.
  final String wireValue;

  /// Parses [wireValue] into a [VideoPlayerLinuxRendererType].
  static VideoPlayerLinuxRendererType fromWireValue(String? wireValue) {
    return switch (wireValue) {
      'gl_texture' => VideoPlayerLinuxRendererType.glTexture,
      'pixel_buffer' => VideoPlayerLinuxRendererType.pixelBuffer,
      _ => VideoPlayerLinuxRendererType.unknown,
    };
  }
}

/// Wire payload for [VideoPlayerLinuxMethods.create].
@immutable
final class CreatePlayerRequest {
  /// Creates a [CreatePlayerRequest].
  const CreatePlayerRequest({
    required this.sourceType,
    this.uri,
    this.asset,
    this.packageName,
    this.formatHint,
    this.httpHeaders = const <String, String>{},
    this.backBufferDurationMs,
  });

  /// Wire string for [DataSourceType]: `'asset'`, `'network'`, `'file'`, or
  /// `'contentUri'`.
  final String sourceType;

  /// Network or file URI (`'https://...'` or `'file:///...'`).
  final String? uri;

  /// Asset path relative to the app or package (for `'asset'` sources).
  final String? asset;

  /// Package name containing [asset], if loaded from a package.
  final String? packageName;

  /// Optional format hint string (`'dash'`, `'hls'`, `'ss'`, `'other'`).
  final String? formatHint;

  /// HTTP headers to forward to GStreamer HTTP sources (`souphttpsrc`).
  final Map<String, String> httpHeaders;

  /// Optional back-buffer duration in milliseconds.
  final int? backBufferDurationMs;

  /// Serializes this request into the `StandardMethodCodec` map payload.
  Map<String, Object?> toMap() {
    return <String, Object?>{
      'sourceType': sourceType,
      'uri': uri,
      'asset': asset,
      'packageName': packageName,
      'formatHint': formatHint,
      'httpHeaders': Map<String, String>.of(httpHeaders),
      'backBufferDurationMs': backBufferDurationMs,
    };
  }

  /// Converts a [DataSourceType] to its wire string.
  static String encodeSourceType(DataSourceType type) {
    return switch (type) {
      DataSourceType.asset => 'asset',
      DataSourceType.network => 'network',
      DataSourceType.file => 'file',
      DataSourceType.contentUri => 'contentUri',
    };
  }

  /// Converts an optional [VideoFormat] to its wire string.
  static String? encodeFormatHint(VideoFormat? format) {
    return switch (format) {
      null => null,
      VideoFormat.dash => 'dash',
      VideoFormat.hls => 'hls',
      VideoFormat.ss => 'ss',
      VideoFormat.other => 'other',
    };
  }
}

/// Wire response returned by [VideoPlayerLinuxMethods.create].
@immutable
final class CreatePlayerResponse {
  /// Creates a [CreatePlayerResponse].
  const CreatePlayerResponse({required this.playerId, required this.textureId});

  /// Decodes [map] returned by [VideoPlayerLinuxMethods.create].
  factory CreatePlayerResponse.fromMap(Map<Object?, Object?> map) {
    final int? playerId = _asInt(map['playerId']);
    final int? textureId = _asInt(map['textureId']);
    if (playerId == null || textureId == null) {
      throw FormatException(
        'Invalid create response: expected integer playerId and textureId, '
        'got $map',
      );
    }
    return CreatePlayerResponse(playerId: playerId, textureId: textureId);
  }

  /// Unique native player identifier.
  final int playerId;

  /// Flutter texture ID registered with `FlTextureRegistrar`.
  final int textureId;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is CreatePlayerResponse &&
            playerId == other.playerId &&
            textureId == other.textureId;
  }

  @override
  int get hashCode => Object.hash(playerId, textureId);

  @override
  String toString() =>
      'CreatePlayerResponse(playerId: $playerId, textureId: $textureId)';
}

/// Structured renderer and GStreamer diagnostic metadata for a Linux video
/// player instance.
@immutable
final class VideoPlayerLinuxDiagnostics {
  /// Creates a [VideoPlayerLinuxDiagnostics] snapshot.
  const VideoPlayerLinuxDiagnostics({
    required this.playerId,
    required this.textureId,
    required this.rendererType,
    this.fallbackReason,
    this.gstreamerVersion,
    this.videoCodec,
    this.audioCodec,
    this.isLive = false,
    this.hardwareAccelerated = false,
  });

  /// Decodes a diagnostics map from native code.
  factory VideoPlayerLinuxDiagnostics.fromMap(Map<Object?, Object?> map) {
    final int? playerId = _asInt(map['playerId']);
    final int? textureId = _asInt(map['textureId']);
    if (playerId == null || textureId == null) {
      throw FormatException(
        'Invalid diagnostics map: expected integer playerId and textureId, '
        'got $map',
      );
    }
    return VideoPlayerLinuxDiagnostics(
      playerId: playerId,
      textureId: textureId,
      rendererType: VideoPlayerLinuxRendererType.fromWireValue(
        _asString(map['rendererType']),
      ),
      fallbackReason: _asString(map['fallbackReason']),
      gstreamerVersion: _asString(map['gstreamerVersion']),
      videoCodec: _asString(map['videoCodec']),
      audioCodec: _asString(map['audioCodec']),
      isLive: _asBool(map['isLive']) ?? false,
      hardwareAccelerated: _asBool(map['hardwareAccelerated']) ?? false,
    );
  }

  /// Native player ID.
  final int playerId;

  /// Registered Flutter texture ID.
  final int textureId;

  /// Active rendering path (`gl_texture` or `pixel_buffer`).
  final VideoPlayerLinuxRendererType rendererType;

  /// Non-null diagnostic reason when the renderer fell back from OpenGL to
  /// software pixel-buffer rendering.
  final String? fallbackReason;

  /// Runtime GStreamer version string (e.g., `'1.28.9'`).
  final String? gstreamerVersion;

  /// Detected video codec description, if available.
  final String? videoCodec;

  /// Detected audio codec description, if available.
  final String? audioCodec;

  /// Whether the underlying GStreamer stream is live.
  final bool isLive;

  /// Whether a hardware video decoder (e.g., VA-API, NVDEC, V4L2) is active.
  final bool hardwareAccelerated;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is VideoPlayerLinuxDiagnostics &&
            playerId == other.playerId &&
            textureId == other.textureId &&
            rendererType == other.rendererType &&
            fallbackReason == other.fallbackReason &&
            gstreamerVersion == other.gstreamerVersion &&
            videoCodec == other.videoCodec &&
            audioCodec == other.audioCodec &&
            isLive == other.isLive &&
            hardwareAccelerated == other.hardwareAccelerated;
  }

  @override
  int get hashCode => Object.hash(
    playerId,
    textureId,
    rendererType,
    fallbackReason,
    gstreamerVersion,
    videoCodec,
    audioCodec,
    isLive,
    hardwareAccelerated,
  );

  @override
  String toString() {
    return 'VideoPlayerLinuxDiagnostics('
        'playerId: $playerId, '
        'textureId: $textureId, '
        'rendererType: ${rendererType.wireValue}, '
        'fallbackReason: $fallbackReason, '
        'gstreamerVersion: $gstreamerVersion, '
        'videoCodec: $videoCodec, '
        'audioCodec: $audioCodec, '
        'isLive: $isLive, '
        'hardwareAccelerated: $hardwareAccelerated)';
  }
}

/// Structured diagnostic details attached to `PlatformException.details` by
/// the Linux native plugin.
@immutable
final class VideoPlayerLinuxErrorDetails {
  /// Creates a [VideoPlayerLinuxErrorDetails] instance.
  const VideoPlayerLinuxErrorDetails({
    this.gstreamerDomain,
    this.gstreamerCode,
    this.debugInfo,
    this.missingPlugins = const <String>[],
    this.suggestedPackages = const <String>[],
    this.rendererType,
    this.sourceUri,
  });

  /// Attempts to parse `PlatformException.details` into structured details.
  ///
  /// Returns `null` if [details] is not a `Map`.
  static VideoPlayerLinuxErrorDetails? tryFromObject(Object? details) {
    if (details is! Map<Object?, Object?>) {
      return null;
    }
    return VideoPlayerLinuxErrorDetails(
      gstreamerDomain: _asString(details['gstreamerDomain']),
      gstreamerCode: _asInt(details['gstreamerCode']),
      debugInfo: _asString(details['debugInfo']),
      missingPlugins: _asStringList(details['missingPlugins']),
      suggestedPackages: _asStringList(details['suggestedPackages']),
      rendererType: details['rendererType'] == null
          ? null
          : VideoPlayerLinuxRendererType.fromWireValue(
              _asString(details['rendererType']),
            ),
      sourceUri: _asString(details['sourceUri']),
    );
  }

  /// GStreamer `GError` domain string (e.g., `'gst-stream-error-quark'`).
  final String? gstreamerDomain;

  /// GStreamer `GError` numeric code.
  final int? gstreamerCode;

  /// GStreamer debug string from `gst_message_parse_error`.
  final String? debugInfo;

  /// Descriptions of missing GStreamer plugins (populated for
  /// [VideoPlayerLinuxErrorCode.missingCodec]).
  final List<String> missingPlugins;

  /// Suggested Linux packages to install for missing codecs.
  final List<String> suggestedPackages;

  /// Active renderer type at the time of the error, if known.
  final VideoPlayerLinuxRendererType? rendererType;

  /// Media source URI associated with the error, if available.
  final String? sourceUri;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is VideoPlayerLinuxErrorDetails &&
            gstreamerDomain == other.gstreamerDomain &&
            gstreamerCode == other.gstreamerCode &&
            debugInfo == other.debugInfo &&
            listEquals(missingPlugins, other.missingPlugins) &&
            listEquals(suggestedPackages, other.suggestedPackages) &&
            rendererType == other.rendererType &&
            sourceUri == other.sourceUri;
  }

  @override
  int get hashCode => Object.hash(
    gstreamerDomain,
    gstreamerCode,
    debugInfo,
    Object.hashAll(missingPlugins),
    Object.hashAll(suggestedPackages),
    rendererType,
    sourceUri,
  );

  @override
  String toString() {
    return 'VideoPlayerLinuxErrorDetails('
        'gstreamerDomain: $gstreamerDomain, '
        'gstreamerCode: $gstreamerCode, '
        'debugInfo: $debugInfo, '
        'missingPlugins: $missingPlugins, '
        'suggestedPackages: $suggestedPackages, '
        'rendererType: ${rendererType?.wireValue}, '
        'sourceUri: $sourceUri)';
  }
}

/// Sealed base class for events emitted on
/// [VideoPlayerLinuxChannels.eventsForPlayer].
@immutable
sealed class LinuxVideoEvent {
  const LinuxVideoEvent();

  /// Parses an untyped event map from `EventChannel.receiveBroadcastStream`.
  factory LinuxVideoEvent.fromMap(Map<Object?, Object?> map) {
    final String? eventName = _asString(map['event']);
    return switch (eventName) {
      'initialized' => LinuxInitializedEvent(
        duration: Duration(milliseconds: _asInt(map['duration']) ?? 0),
        width: _asInt(map['width']) ?? 0,
        height: _asInt(map['height']) ?? 0,
        rotationCorrection: _asInt(map['rotationCorrection']) ?? 0,
        rendererType: VideoPlayerLinuxRendererType.fromWireValue(
          _asString(map['rendererType']),
        ),
        fallbackReason: _asString(map['fallbackReason']),
        isLive: _asBool(map['isLive']) ?? false,
        videoCodec: _asString(map['videoCodec']),
        audioCodec: _asString(map['audioCodec']),
        hardwareAccelerated: _asBool(map['hardwareAccelerated']) ?? false,
      ),
      'completed' => const LinuxCompletedEvent(),
      'bufferingStart' => const LinuxBufferingStartEvent(),
      'bufferingEnd' => const LinuxBufferingEndEvent(),
      'bufferingUpdate' => LinuxBufferingUpdateEvent(
        buffered: _parseBufferedRanges(map['values']),
      ),
      'isPlayingStateUpdate' => LinuxIsPlayingStateUpdateEvent(
        isPlaying: _asBool(map['isPlaying']) ?? false,
      ),
      'rendererFallback' => LinuxRendererFallbackEvent(
        fromRenderer: VideoPlayerLinuxRendererType.fromWireValue(
          _asString(map['fromRenderer']),
        ),
        toRenderer: VideoPlayerLinuxRendererType.fromWireValue(
          _asString(map['toRenderer']),
        ),
        reason: _asString(map['reason']) ?? '',
      ),
      _ => LinuxUnknownEvent(rawEventName: eventName),
    };
  }
}

/// Emitted at most once when the pipeline prerolls and media metadata is ready.
@immutable
final class LinuxInitializedEvent extends LinuxVideoEvent {
  /// Creates a [LinuxInitializedEvent].
  const LinuxInitializedEvent({
    required this.duration,
    required this.width,
    required this.height,
    this.rotationCorrection = 0,
    this.rendererType = VideoPlayerLinuxRendererType.unknown,
    this.fallbackReason,
    this.isLive = false,
    this.videoCodec,
    this.audioCodec,
    this.hardwareAccelerated = false,
  });

  /// Media duration (`Duration.zero` for live or unknown-duration streams).
  final Duration duration;

  /// Video frame width in pixels (`0` for audio-only streams).
  final int width;

  /// Video frame height in pixels (`0` for audio-only streams).
  final int height;

  /// Clockwise rotation correction in degrees (`0`, `90`, `180`, or `270`).
  final int rotationCorrection;

  /// Active rendering path selected for this player.
  final VideoPlayerLinuxRendererType rendererType;

  /// Diagnostic reason if the renderer fell back from GL to pixel buffer.
  final String? fallbackReason;

  /// Whether the stream is live.
  final bool isLive;

  /// Detected video codec description, if known.
  final String? videoCodec;

  /// Detected audio codec description, if known.
  final String? audioCodec;

  /// Whether a hardware decoder is in use.
  final bool hardwareAccelerated;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is LinuxInitializedEvent &&
            duration == other.duration &&
            width == other.width &&
            height == other.height &&
            rotationCorrection == other.rotationCorrection &&
            rendererType == other.rendererType &&
            fallbackReason == other.fallbackReason &&
            isLive == other.isLive &&
            videoCodec == other.videoCodec &&
            audioCodec == other.audioCodec &&
            hardwareAccelerated == other.hardwareAccelerated;
  }

  @override
  int get hashCode => Object.hash(
    duration,
    width,
    height,
    rotationCorrection,
    rendererType,
    fallbackReason,
    isLive,
    videoCodec,
    audioCodec,
    hardwareAccelerated,
  );
}

/// Emitted when playback reaches end-of-stream and looping is disabled.
@immutable
final class LinuxCompletedEvent extends LinuxVideoEvent {
  /// Creates a [LinuxCompletedEvent].
  const LinuxCompletedEvent();
}

/// Emitted when the pipeline enters a buffering state.
@immutable
final class LinuxBufferingStartEvent extends LinuxVideoEvent {
  /// Creates a [LinuxBufferingStartEvent].
  const LinuxBufferingStartEvent();
}

/// Emitted when the pipeline exits a buffering state.
@immutable
final class LinuxBufferingEndEvent extends LinuxVideoEvent {
  /// Creates a [LinuxBufferingEndEvent].
  const LinuxBufferingEndEvent();
}

/// Emitted when buffered media ranges are updated.
@immutable
final class LinuxBufferingUpdateEvent extends LinuxVideoEvent {
  /// Creates a [LinuxBufferingUpdateEvent].
  const LinuxBufferingUpdateEvent({required this.buffered});

  /// Buffered ranges represented as `[start, end]` durations.
  final List<DurationRange> buffered;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is LinuxBufferingUpdateEvent &&
            listEquals(buffered, other.buffered);
  }

  @override
  int get hashCode => Object.hashAll(buffered);
}

/// Emitted when native playback transitions between playing and paused.
@immutable
final class LinuxIsPlayingStateUpdateEvent extends LinuxVideoEvent {
  /// Creates a [LinuxIsPlayingStateUpdateEvent].
  const LinuxIsPlayingStateUpdateEvent({required this.isPlaying});

  /// Whether the player is currently playing.
  final bool isPlaying;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is LinuxIsPlayingStateUpdateEvent && isPlaying == other.isPlaying;
  }

  @override
  int get hashCode => isPlaying.hashCode;
}

/// Non-fatal diagnostic event emitted when the renderer falls back to a
/// different texture backend (e.g., `gl_texture` -> `pixel_buffer`).
@immutable
final class LinuxRendererFallbackEvent extends LinuxVideoEvent {
  /// Creates a [LinuxRendererFallbackEvent].
  const LinuxRendererFallbackEvent({
    required this.fromRenderer,
    required this.toRenderer,
    required this.reason,
  });

  /// Original renderer that failed or was unavailable.
  final VideoPlayerLinuxRendererType fromRenderer;

  /// Fallback renderer now active.
  final VideoPlayerLinuxRendererType toRenderer;

  /// Human-readable reason for the fallback.
  final String reason;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is LinuxRendererFallbackEvent &&
            fromRenderer == other.fromRenderer &&
            toRenderer == other.toRenderer &&
            reason == other.reason;
  }

  @override
  int get hashCode => Object.hash(fromRenderer, toRenderer, reason);
}

/// Fallback event wrapper for unrecognized event discriminator strings.
@immutable
final class LinuxUnknownEvent extends LinuxVideoEvent {
  /// Creates a [LinuxUnknownEvent].
  const LinuxUnknownEvent({this.rawEventName});

  /// The unrecognized `'event'` string, if present.
  final String? rawEventName;

  @override
  bool operator ==(Object other) {
    return identical(this, other) ||
        other is LinuxUnknownEvent && rawEventName == other.rawEventName;
  }

  @override
  int get hashCode => rawEventName.hashCode;
}

/// Decodes a list of native audio track maps from
/// [VideoPlayerLinuxMethods.getAudioTracks].
List<VideoAudioTrack> parseNativeAudioTracks(List<Object?>? rawTracks) {
  if (rawTracks == null) {
    return const <VideoAudioTrack>[];
  }
  final tracks = <VideoAudioTrack>[];
  for (final Object? entry in rawTracks) {
    if (entry is! Map<Object?, Object?>) {
      continue;
    }
    final String? id = _asString(entry['id']);
    if (id == null) {
      continue;
    }
    tracks.add(
      VideoAudioTrack(
        id: id,
        label: _asString(entry['label']),
        language: _asString(entry['language']),
        isSelected: _asBool(entry['isSelected']) ?? false,
        bitrate: _asInt(entry['bitrate']),
        sampleRate: _asInt(entry['sampleRate']),
        channelCount: _asInt(entry['channelCount']),
        codec: _asString(entry['codec']),
      ),
    );
  }
  return tracks;
}

/// Decodes a list of native video track maps from
/// [VideoPlayerLinuxMethods.getVideoTracks].
List<VideoTrack> parseNativeVideoTracks(List<Object?>? rawTracks) {
  if (rawTracks == null) {
    return const <VideoTrack>[];
  }
  final tracks = <VideoTrack>[];
  for (final Object? entry in rawTracks) {
    if (entry is! Map<Object?, Object?>) {
      continue;
    }
    final String? id = _asString(entry['id']);
    if (id == null) {
      continue;
    }
    final int? width = _asInt(entry['width']);
    final int? height = _asInt(entry['height']);
    final String? label =
        _asString(entry['label']) ??
        (width != null && height != null ? '${height}p' : null);
    tracks.add(
      VideoTrack(
        id: id,
        isSelected: _asBool(entry['isSelected']) ?? false,
        label: label,
        bitrate: _asInt(entry['bitrate']),
        width: width,
        height: height,
        frameRate: _asDouble(entry['frameRate']),
        codec: _asString(entry['codec']),
      ),
    );
  }
  return tracks;
}

List<DurationRange> _parseBufferedRanges(Object? rawValues) {
  if (rawValues is! List<Object?>) {
    return const <DurationRange>[];
  }
  final ranges = <DurationRange>[];
  for (final Object? pair in rawValues) {
    if (pair is List<Object?> && pair.length >= 2) {
      final int? startMs = _asInt(pair[0]);
      final int? endMs = _asInt(pair[1]);
      if (startMs != null &&
          endMs != null &&
          startMs >= 0 &&
          endMs >= startMs) {
        ranges.add(
          DurationRange(
            Duration(milliseconds: startMs),
            Duration(milliseconds: endMs),
          ),
        );
      }
    }
  }
  return ranges;
}

String? _asString(Object? value) => value is String ? value : null;

bool? _asBool(Object? value) => value is bool ? value : null;

int? _asInt(Object? value) {
  if (value is int) {
    return value;
  }
  if (value is num) {
    return value.toInt();
  }
  return null;
}

double? _asDouble(Object? value) {
  if (value is double) {
    return value;
  }
  if (value is num) {
    return value.toDouble();
  }
  return null;
}

List<String> _asStringList(Object? value) {
  if (value is! List<Object?>) {
    return const <String>[];
  }
  return <String>[
    for (final Object? item in value)
      if (item is String) item,
  ];
}
