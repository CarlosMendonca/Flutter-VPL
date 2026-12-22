// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_linux/src/messages.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  late List<MethodCall> methodLog;
  late VideoPlayerLinux plugin;

  setUp(() {
    methodLog = <MethodCall>[];
    const controlChannel = MethodChannel(VideoPlayerLinuxChannels.control);
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(controlChannel, (MethodCall call) async {
          methodLog.add(call);
          if (call.method == VideoPlayerLinuxMethods.create) {
            return <String, Object?>{'playerId': 1, 'textureId': 1};
          }
          return null;
        });

    plugin = VideoPlayerLinux(controlChannel: controlChannel);
  });

  tearDown(() {
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(
          const MethodChannel(VideoPlayerLinuxChannels.control),
          null,
        );
  });

  group('URI scheme hardening', () {
    final unsafeNetworkUris = <String>[
      '',
      '   ',
      'javascript:alert(1)',
      'JAVASCRIPT:alert(1)',
      'data:video/mp4;base64,AAAA',
      'vbscript:msgbox(1)',
      'file:///etc/passwd',
      'rtp://239.0.0.1:5004',
      'udp://127.0.0.1:1234',
      'mms://example.com/stream',
      'https://',
      'http://example.com/a\r\nInjected: yes',
      'https://example.com/a\x00.mp4',
    ];

    for (final String uri in unsafeNetworkUris) {
      test(
        'rejects unsafe network URI: ${uri.replaceAll('\r', r'\r').replaceAll('\n', r'\n').replaceAll('\x00', r'\0')}',
        () async {
          await expectLater(
            plugin.createWithOptions(
              VideoCreationOptions(
                dataSource: DataSource(
                  sourceType: DataSourceType.network,
                  uri: uri,
                ),
                viewType: VideoViewType.textureView,
              ),
            ),
            throwsArgumentError,
          );
          expect(methodLog, isEmpty);
        },
      );
    }

    test('accepts allowed network schemes (http, https, rtsp, rtmp)', () async {
      for (final String uri in <String>[
        'http://example.com/video.mp4',
        'https://example.com/video.mp4',
        'rtsp://stream.example.com:554/live',
        'rtmp://live.example.com/app/stream',
      ]) {
        final int? id = await plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.network,
              uri: uri,
            ),
            viewType: VideoViewType.textureView,
          ),
        );
        expect(id, 1);
      }
      expect(methodLog, hasLength(4));
    });

    test('rejects null URI for network source', () async {
      await expectLater(
        plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(sourceType: DataSourceType.network),
            viewType: VideoViewType.textureView,
          ),
        ),
        throwsArgumentError,
      );
      expect(methodLog, isEmpty);
    });

    final unsafeFileUris = <String>[
      '',
      '   ',
      'javascript:alert(1)',
      'data:text/plain,hello',
      'https://example.com/video.mp4',
      'file:///tmp/bad\x00.mp4',
      '/tmp/bad\r\n.mp4',
    ];

    for (final String uri in unsafeFileUris) {
      test(
        'rejects unsafe file URI: ${uri.replaceAll('\r', r'\r').replaceAll('\n', r'\n').replaceAll('\x00', r'\0')}',
        () async {
          await expectLater(
            plugin.createWithOptions(
              VideoCreationOptions(
                dataSource: DataSource(
                  sourceType: DataSourceType.file,
                  uri: uri,
                ),
                viewType: VideoViewType.textureView,
              ),
            ),
            throwsArgumentError,
          );
          expect(methodLog, isEmpty);
        },
      );
    }

    test(
      'rejects contentUri with structured unsupported_source PlatformException',
      () async {
        await expectLater(
          plugin.createWithOptions(
            VideoCreationOptions(
              dataSource: DataSource(
                sourceType: DataSourceType.contentUri,
                uri: 'content://media/external/video/media/1',
              ),
              viewType: VideoViewType.textureView,
            ),
          ),
          throwsA(
            isA<PlatformException>().having(
              (PlatformException e) => e.code,
              'code',
              VideoPlayerLinuxErrorCode.unsupportedSource,
            ),
          ),
        );
        expect(methodLog, isEmpty);
      },
    );
  });

  group('Asset path traversal hardening', () {
    final unsafeAssets = <String>[
      '',
      '   ',
      '../secret.mp4',
      'assets/../../etc/passwd',
      'assets/./clip.mp4',
      '/etc/passwd',
      r'\etc\passwd',
      r'assets\video.mp4',
      'assets/video.mp4\x00.png',
      'assets/video\n.mp4',
    ];

    for (final String asset in unsafeAssets) {
      test(
        'rejects unsafe asset path: ${asset.replaceAll('\n', r'\n').replaceAll('\x00', r'\0')}',
        () async {
          await expectLater(
            plugin.createWithOptions(
              VideoCreationOptions(
                dataSource: DataSource(
                  sourceType: DataSourceType.asset,
                  asset: asset,
                ),
                viewType: VideoViewType.textureView,
              ),
            ),
            throwsArgumentError,
          );
          expect(methodLog, isEmpty);
        },
      );
    }

    test('rejects traversal in package name', () async {
      await expectLater(
        plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.asset,
              asset: 'assets/video.mp4',
              package: '../other',
            ),
            viewType: VideoViewType.textureView,
          ),
        ),
        throwsArgumentError,
      );
      expect(methodLog, isEmpty);
    });
  });

  group('HTTP header CRLF injection hardening', () {
    test('rejects CRLF and null bytes in header keys and values', () async {
      final maliciousHeaderSets = <Map<String, String>>[
        <String, String>{'X-Test': 'value\r\nX-Injected: evil'},
        <String, String>{'X-Test': 'value\nInjected'},
        <String, String>{'X-Test': 'value\rInjected'},
        <String, String>{'X-Test': 'value\x00null'},
        <String, String>{'Bad\r\nKey': 'value'},
        <String, String>{'Bad:Key': 'value'},
        <String, String>{'Bad Key': 'value'},
        <String, String>{'': 'value'},
      ];

      for (final Map<String, String> headers in maliciousHeaderSets) {
        await expectLater(
          plugin.createWithOptions(
            VideoCreationOptions(
              dataSource: DataSource(
                sourceType: DataSourceType.network,
                uri: 'https://example.com/video.mp4',
                httpHeaders: headers,
              ),
              viewType: VideoViewType.textureView,
            ),
          ),
          throwsArgumentError,
        );
      }
      expect(methodLog, isEmpty);
    });

    test('accepts valid RFC 7230 HTTP headers', () async {
      final int? id = await plugin.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.network,
            uri: 'https://example.com/video.mp4',
            httpHeaders: <String, String>{
              'User-Agent': 'FlutterVideoPlayer/0.1',
              'Authorization': 'Bearer abc.def_123',
              'X-Custom-Token': 'value; param=1',
            },
          ),
          viewType: VideoViewType.textureView,
        ),
      );
      expect(id, 1);
      expect(methodLog, hasLength(1));
    });
  });

  group('Numeric and parameter bounds hardening', () {
    test(
      'setVolume rejects negative, >1.0, NaN, and infinite values',
      () async {
        for (final double badVolume in <double>[
          -0.01,
          1.01,
          double.nan,
          double.infinity,
          double.negativeInfinity,
        ]) {
          await expectLater(
            plugin.setVolume(1, badVolume),
            throwsArgumentError,
          );
        }
        expect(methodLog, isEmpty);

        // Boundary values 0.0 and 1.0 are valid.
        await plugin.setVolume(1, 0);
        await plugin.setVolume(1, 1);
        expect(methodLog, hasLength(2));
      },
    );

    test('setPlaybackSpeed rejects <= 0, NaN, and infinite values', () async {
      for (final double badSpeed in <double>[
        0,
        -0.5,
        double.nan,
        double.infinity,
        double.negativeInfinity,
      ]) {
        await expectLater(
          plugin.setPlaybackSpeed(1, badSpeed),
          throwsArgumentError,
        );
      }
      expect(methodLog, isEmpty);
    });

    test('seekTo rejects negative Duration', () async {
      await expectLater(
        plugin.seekTo(1, const Duration(milliseconds: -1)),
        throwsArgumentError,
      );
      expect(methodLog, isEmpty);

      await plugin.seekTo(1, Duration.zero);
      expect(methodLog, hasLength(1));
    });

    test(
      'selectAudioTrack and selectVideoTrack reject malformed trackIds',
      () async {
        for (final String badId in <String>['', '-1', 'abc', '0_1', '1\n']) {
          await expectLater(
            plugin.selectAudioTrack(1, badId),
            throwsArgumentError,
          );
          await expectLater(
            plugin.selectVideoTrack(
              1,
              VideoTrack(id: badId, isSelected: false),
            ),
            throwsArgumentError,
          );
        }
        expect(methodLog, isEmpty);
      },
    );
  });
}
