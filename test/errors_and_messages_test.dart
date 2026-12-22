// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_linux/src/messages.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

void main() {
  group('MissingCodecException', () {
    test('parses structured missing_codec PlatformException', () {
      final exception = PlatformException(
        code: VideoPlayerLinuxErrorCode.missingCodec,
        message: 'Required GStreamer plugin not installed',
        details: <String, Object?>{
          'gstreamerDomain': 'gst-core-error-quark',
          'gstreamerCode': 12,
          'debugInfo': 'gstdecodebin2.c: missing H.264 decoder',
          'missingPlugins': <String>['H.264 (High Profile) decoder'],
          'suggestedPackages': <String>[
            'gstreamer1.0-libav',
            'gstreamer1.0-plugins-ugly',
          ],
          'rendererType': 'gl_texture',
          'sourceUri': 'https://example.com/movie.mp4',
        },
      );

      expect(isMissingCodecError(exception), isTrue);
      expect(isRendererFallbackFailedError(exception), isFalse);

      final MissingCodecException? parsed = MissingCodecException.tryParse(
        exception,
      );
      expect(parsed, isNotNull);
      expect(parsed!.message, 'Required GStreamer plugin not installed');
      expect(parsed.missingPlugins, <String>['H.264 (High Profile) decoder']);
      expect(parsed.suggestedPackages, <String>[
        'gstreamer1.0-libav',
        'gstreamer1.0-plugins-ugly',
      ]);
      expect(parsed.sourceUri, 'https://example.com/movie.mp4');
      expect(parsed.debugInfo, 'gstdecodebin2.c: missing H.264 decoder');
      expect(parsed.cause, same(exception));
      expect(
        parsed.installHint,
        contains('gstreamer1.0-libav gstreamer1.0-plugins-ugly'),
      );
      expect(parsed.toString(), contains('MissingCodecException'));
    });

    test('formats distro-prefixed suggestedPackages cleanly in installHint', () {
      final exception = PlatformException(
        code: VideoPlayerLinuxErrorCode.missingCodec,
        message: 'Missing H.264 decoder',
        details: <String, Object?>{
          'missingPlugins': <String>['H.264 decoder'],
          'suggestedPackages': <String>[
            'apt: gstreamer1.0-libav gstreamer1.0-plugins-ugly',
            'dnf: gstreamer1-plugin-libav',
            'pacman: gst-libav',
            'emerge: media-plugins/gst-plugins-libav media-libs/gst-plugins-ugly',
            'nix: gst_all_1.gst-libav gst_all_1.gst-plugins-ugly',
            'flatpak: org.freedesktop.Platform.ffmpeg-full',
          ],
        },
      );

      final MissingCodecException? parsed = MissingCodecException.tryParse(
        exception,
      );
      expect(parsed, isNotNull);
      expect(
        parsed!.installHint,
        contains(
          'sudo apt install gstreamer1.0-libav gstreamer1.0-plugins-ugly',
        ),
      );
      expect(
        parsed.installHint,
        contains('sudo dnf install gstreamer1-plugin-libav'),
      );
      expect(parsed.installHint, contains('sudo pacman -S gst-libav'));
      expect(
        parsed.installHint,
        contains(
          'emerge --ask media-plugins/gst-plugins-libav '
          'media-libs/gst-plugins-ugly',
        ),
      );
      expect(
        parsed.installHint,
        contains('gst_all_1.gst-libav gst_all_1.gst-plugins-ugly'),
      );
      expect(parsed.installHint, contains('GST_PLUGIN_SYSTEM_PATH_1_0'));
      expect(
        parsed.installHint,
        contains('flatpak install org.freedesktop.Platform.ffmpeg-full'),
      );
      expect(parsed.installHint, isNot(contains('sudo apt install apt:')));
      expect(parsed.installHint, isNot(contains('sudo apt install emerge:')));
      expect(parsed.installHint, isNot(contains('sudo apt install nix:')));
    });

    test('returns null for non-missing_codec errors', () {
      final other = PlatformException(
        code: VideoPlayerLinuxErrorCode.networkError,
        message: 'Connection refused',
      );
      expect(MissingCodecException.tryParse(other), isNull);
      expect(MissingCodecException.tryParse(StateError('boom')), isNull);
      expect(isMissingCodecError(other), isFalse);
    });

    test(
      'isRendererFallbackFailedError identifies renderer_fallback_failed',
      () {
        final err = PlatformException(
          code: VideoPlayerLinuxErrorCode.rendererFallbackFailed,
          message: 'Both GL and pixel-buffer textures failed',
        );
        expect(isRendererFallbackFailedError(err), isTrue);
      },
    );

    test('tryParseLinuxErrorDetails handles missing or non-map details', () {
      final withDetails = PlatformException(
        code: VideoPlayerLinuxErrorCode.decodeError,
        message: 'Decode error',
        details: <String, Object?>{
          'gstreamerDomain': 'gst-stream-error-quark',
          'gstreamerCode': 7,
          'rendererType': 'pixel_buffer',
        },
      );
      final VideoPlayerLinuxErrorDetails? details = tryParseLinuxErrorDetails(
        withDetails,
      );
      expect(details, isNotNull);
      expect(details!.gstreamerDomain, 'gst-stream-error-quark');
      expect(details.gstreamerCode, 7);
      expect(details.rendererType, VideoPlayerLinuxRendererType.pixelBuffer);

      expect(
        tryParseLinuxErrorDetails(
          PlatformException(code: 'err', details: 'not-a-map'),
        ),
        isNull,
      );
      expect(tryParseLinuxErrorDetails('not-an-exception'), isNull);
    });
  });

  group('Protocol DTOs and malformed event resilience', () {
    test('CreatePlayerResponse validates required integer fields', () {
      expect(
        CreatePlayerResponse.fromMap(const <String, Object?>{
          'playerId': 1,
          'textureId': 2,
        }),
        const CreatePlayerResponse(playerId: 1, textureId: 2),
      );
      expect(
        () => CreatePlayerResponse.fromMap(const <String, Object?>{
          'playerId': 1,
        }),
        throwsFormatException,
      );
    });

    test(
      'VideoPlayerLinuxDiagnostics validates required fields and equality',
      () {
        final VideoPlayerLinuxDiagnostics a =
            VideoPlayerLinuxDiagnostics.fromMap(const <String, Object?>{
              'playerId': 1,
              'textureId': 10,
              'rendererType': 'pixel_buffer',
              'fallbackReason': 'No GL',
              'isLive': true,
              'hardwareAccelerated': false,
            });
        const b = VideoPlayerLinuxDiagnostics(
          playerId: 1,
          textureId: 10,
          rendererType: VideoPlayerLinuxRendererType.pixelBuffer,
          fallbackReason: 'No GL',
          isLive: true,
        );
        expect(a, b);
        expect(a.hashCode, b.hashCode);
        expect(a.toString(), contains('pixel_buffer'));

        expect(
          () => VideoPlayerLinuxDiagnostics.fromMap(const <String, Object?>{}),
          throwsFormatException,
        );
      },
    );

    test(
      'LinuxVideoEvent.fromMap handles missing or wrong-typed fields safely',
      () {
        expect(
          LinuxVideoEvent.fromMap(const <String, Object?>{
            'event': 'initialized',
            'duration': 'not-an-int',
            'width': null,
            'height': null,
          }),
          const LinuxInitializedEvent(
            duration: Duration.zero,
            width: 0,
            height: 0,
          ),
        );

        expect(
          LinuxVideoEvent.fromMap(const <String, Object?>{'event': 123}),
          const LinuxUnknownEvent(),
        );

        expect(
          LinuxVideoEvent.fromMap(const <String, Object?>{
            'event': 'bufferingUpdate',
            'values': 'not-a-list',
          }),
          const LinuxBufferingUpdateEvent(buffered: <DurationRange>[]),
        );
      },
    );

    test(
      'parseNativeAudioTracks and parseNativeVideoTracks skip malformed entries',
      () {
        expect(parseNativeAudioTracks(null), isEmpty);
        expect(parseNativeVideoTracks(null), isEmpty);

        expect(
          parseNativeAudioTracks(<Object?>[
            'invalid',
            <String, Object?>{'label': 'missing id'},
            <String, Object?>{'id': '0', 'isSelected': true},
          ]),
          hasLength(1),
        );
        expect(
          parseNativeVideoTracks(<Object?>[
            123,
            <String, Object?>{'width': 640},
            <String, Object?>{'id': '0', 'width': 640, 'height': 360},
          ]),
          hasLength(1),
        );
      },
    );
  });
}
