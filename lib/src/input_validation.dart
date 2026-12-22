// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/services.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'messages.dart';

const Set<String> _allowedNetworkSchemes = <String>{
  'http',
  'https',
  'rtsp',
  'rtsps',
  'rtmp',
  'rtmps',
  'rtp',
  'udp',
  'mms',
};

const Set<String> _hostRequiredSchemes = <String>{
  'http',
  'https',
  'rtsp',
  'rtsps',
  'rtmp',
  'rtmps',
  'mms',
};

final RegExp _schemePrefixPattern = RegExp('^[a-zA-Z][a-zA-Z0-9+.-]*:');
final RegExp _rfc7230TokenPattern = RegExp(r"^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$");
final RegExp _packageNamePattern = RegExp(r'^[a-zA-Z_][a-zA-Z0-9_]*$');
final RegExp _trackIdPattern = RegExp(r'^[0-9]+$');

/// Validates [options] and builds a normalized [CreatePlayerRequest].
///
/// Throws [ArgumentError] on unsafe URIs, path traversal in asset paths,
/// malformed HTTP headers, or invalid numeric options.
/// Throws [PlatformException] with [VideoPlayerLinuxErrorCode.unsupportedSource]
/// for [DataSourceType.contentUri].
CreatePlayerRequest validateAndBuildCreateRequest(
  VideoCreationOptions options,
) {
  final DataSource dataSource = options.dataSource;
  final int? backBufferDurationMs =
      options.videoPlayerOptions?.backBufferDurationMs;
  if (backBufferDurationMs != null && backBufferDurationMs < 0) {
    throw ArgumentError.value(
      backBufferDurationMs,
      'backBufferDurationMs',
      'Must be greater than or equal to 0.',
    );
  }

  final Map<String, String> validatedHeaders = validateHttpHeaders(
    dataSource.httpHeaders,
  );

  switch (dataSource.sourceType) {
    case DataSourceType.network:
      final String uri = validateNetworkUri(dataSource.uri);
      return CreatePlayerRequest(
        sourceType: CreatePlayerRequest.encodeSourceType(
          DataSourceType.network,
        ),
        uri: uri,
        formatHint: CreatePlayerRequest.encodeFormatHint(dataSource.formatHint),
        httpHeaders: validatedHeaders,
        backBufferDurationMs: backBufferDurationMs,
      );
    case DataSourceType.file:
      final String uri = validateFileUri(dataSource.uri);
      return CreatePlayerRequest(
        sourceType: CreatePlayerRequest.encodeSourceType(DataSourceType.file),
        uri: uri,
        httpHeaders: validatedHeaders,
        backBufferDurationMs: backBufferDurationMs,
      );
    case DataSourceType.asset:
      final String asset = validateAssetPath(
        dataSource.asset,
        packageName: dataSource.package,
      );
      return CreatePlayerRequest(
        sourceType: CreatePlayerRequest.encodeSourceType(DataSourceType.asset),
        asset: asset,
        packageName: dataSource.package,
        backBufferDurationMs: backBufferDurationMs,
      );
    case DataSourceType.contentUri:
      throw PlatformException(
        code: VideoPlayerLinuxErrorCode.unsupportedSource,
        message: 'DataSourceType.contentUri is only supported on Android.',
        details: <String, Object?>{'sourceUri': dataSource.uri},
      );
  }
}

/// Validates a network media URI against allowed streaming schemes and control
/// character injection.
String validateNetworkUri(String? rawUri) {
  if (rawUri == null || rawUri.trim().isEmpty) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'Network URI must be a non-empty string.',
    );
  }
  if (_containsControlChars(rawUri)) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'Network URI must not contain CR, LF, or null bytes.',
    );
  }

  final Uri? parsed = Uri.tryParse(rawUri);
  if (parsed == null || !parsed.hasScheme) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'Network URI must be a valid URI with an explicit scheme.',
    );
  }

  final String scheme = parsed.scheme.toLowerCase();
  if (!_allowedNetworkSchemes.contains(scheme)) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'Unsupported or unsafe network URI scheme "$scheme".',
    );
  }
  if (_hostRequiredSchemes.contains(scheme) && parsed.host.isEmpty) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'Network URI with scheme "$scheme" must include a non-empty host.',
    );
  }

  return rawUri;
}

/// Validates a local file URI or filesystem path and normalizes bare paths to
/// `file://` URIs.
String validateFileUri(String? rawUri) {
  if (rawUri == null || rawUri.trim().isEmpty) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'File URI must be a non-empty string.',
    );
  }
  if (_containsControlChars(rawUri)) {
    throw ArgumentError.value(
      rawUri,
      'uri',
      'File URI must not contain CR, LF, or null bytes.',
    );
  }

  if (_schemePrefixPattern.hasMatch(rawUri)) {
    final Uri? parsed = Uri.tryParse(rawUri);
    if (parsed == null || parsed.scheme.toLowerCase() != 'file') {
      throw ArgumentError.value(
        rawUri,
        'uri',
        'File data sources only allow the "file" URI scheme.',
      );
    }
    if (parsed.path.isEmpty) {
      throw ArgumentError.value(
        rawUri,
        'uri',
        'File URI must specify a non-empty path.',
      );
    }
    return parsed.toString();
  }

  return Uri.file(rawUri).toString();
}

/// Validates a Flutter asset path and optional package name against path
/// traversal and control character injection.
String validateAssetPath(String? rawAsset, {String? packageName}) {
  if (rawAsset == null || rawAsset.trim().isEmpty) {
    throw ArgumentError.value(
      rawAsset,
      'asset',
      'Asset path must be a non-empty string.',
    );
  }
  if (_containsControlChars(rawAsset)) {
    throw ArgumentError.value(
      rawAsset,
      'asset',
      'Asset path must not contain CR, LF, or null bytes.',
    );
  }
  if (rawAsset.startsWith('/') || rawAsset.contains(r'\')) {
    throw ArgumentError.value(
      rawAsset,
      'asset',
      r'Asset path must be a relative POSIX path without leading "/" or "\".',
    );
  }

  final List<String> segments = rawAsset.split('/');
  for (final String segment in segments) {
    if (segment == '.' || segment == '..') {
      throw ArgumentError.value(
        rawAsset,
        'asset',
        'Asset path must not contain "." or ".." path traversal segments.',
      );
    }
  }

  if (packageName != null) {
    if (packageName.isEmpty || !_packageNamePattern.hasMatch(packageName)) {
      throw ArgumentError.value(
        packageName,
        'package',
        'Package name must be a valid Dart package identifier.',
      );
    }
  }

  return rawAsset;
}

/// Validates HTTP header names and values against CRLF and null-byte
/// injection.
Map<String, String> validateHttpHeaders(Map<String, String> headers) {
  if (headers.isEmpty) {
    return const <String, String>{};
  }
  final validated = <String, String>{};
  for (final MapEntry<String, String> entry in headers.entries) {
    final String key = entry.key;
    final String value = entry.value;
    if (key.isEmpty ||
        _containsControlChars(key) ||
        !_rfc7230TokenPattern.hasMatch(key)) {
      throw ArgumentError.value(
        key,
        'httpHeaders',
        'Invalid HTTP header name.',
      );
    }
    if (_containsControlChars(value)) {
      throw ArgumentError.value(
        value,
        'httpHeaders[$key]',
        'HTTP header value must not contain CR, LF, or null bytes.',
      );
    }
    validated[key] = value;
  }
  return validated;
}

/// Validates that [volume] is finite and within `[0.0, 1.0]`.
void validateVolume(double volume) {
  if (volume.isNaN || volume.isInfinite || volume < 0.0 || volume > 1.0) {
    throw ArgumentError.value(
      volume,
      'volume',
      'Volume must be a finite number between 0.0 and 1.0 inclusive.',
    );
  }
}

/// Validates that [speed] is finite and strictly greater than `0.0`.
void validatePlaybackSpeed(double speed) {
  if (speed.isNaN || speed.isInfinite || speed <= 0.0) {
    throw ArgumentError.value(
      speed,
      'speed',
      'Playback speed must be a finite number greater than 0.0.',
    );
  }
}

/// Validates that [position] is non-negative.
void validateSeekPosition(Duration position) {
  if (position.isNegative) {
    throw ArgumentError.value(
      position,
      'position',
      'Seek position must not be negative.',
    );
  }
}

/// Validates that [trackId] is a non-negative base-10 integer string.
void validateTrackId(String trackId) {
  if (!_trackIdPattern.hasMatch(trackId)) {
    throw ArgumentError.value(
      trackId,
      'trackId',
      'Track ID must be a non-negative integer string (e.g., "0", "1").',
    );
  }
}

bool _containsControlChars(String value) {
  return value.contains('\r') || value.contains('\n') || value.contains('\x00');
}
