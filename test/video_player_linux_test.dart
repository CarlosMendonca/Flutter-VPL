// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_linux/src/messages.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  late List<MethodCall> methodLog;
  late Map<String, FutureOr<Object?> Function(MethodCall call)> methodHandlers;
  late Map<int, StreamController<Object?>> fakeEventControllers;
  late VideoPlayerLinux plugin;

  setUp(() {
    methodLog = <MethodCall>[];
    methodHandlers = <String, FutureOr<Object?> Function(MethodCall call)>{};
    fakeEventControllers = <int, StreamController<Object?>>{};

    const controlChannel = MethodChannel(VideoPlayerLinuxChannels.control);
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(controlChannel, (MethodCall call) async {
          methodLog.add(call);
          final FutureOr<Object?> Function(MethodCall)? handler =
              methodHandlers[call.method];
          if (handler != null) {
            return handler(call);
          }
          return null;
        });

    plugin = VideoPlayerLinux(
      controlChannel: controlChannel,
      eventStreamFactory: (int playerId) {
        return fakeEventControllers
            .putIfAbsent(playerId, StreamController<Object?>.broadcast)
            .stream;
      },
    );
  });

  tearDown(() async {
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(
          const MethodChannel(VideoPlayerLinuxChannels.control),
          null,
        );
    for (final StreamController<Object?> controller
        in fakeEventControllers.values) {
      await controller.close();
    }
  });

  group('Federated registration', () {
    test('registerWith registers VideoPlayerLinux as platform instance', () {
      VideoPlayerLinux.registerWith();
      expect(VideoPlayerPlatform.instance, isA<VideoPlayerLinux>());
    });
  });

  group('Lifecycle and creation methods', () {
    test('init invokes native init method', () async {
      await plugin.init();

      expect(methodLog, hasLength(1));
      expect(methodLog.single.method, VideoPlayerLinuxMethods.init);
      expect(methodLog.single.arguments, isNull);
    });

    test('create delegates to createWithOptions for network source', () async {
      methodHandlers[VideoPlayerLinuxMethods.create] = (_) => <String, Object?>{
        'playerId': 7,
        'textureId': 42,
      };

      // ignore: deprecated_member_use
      final int? playerId = await plugin.create(
        DataSource(
          sourceType: DataSourceType.network,
          uri: 'https://example.com/video.mp4',
          formatHint: VideoFormat.hls,
          httpHeaders: <String, String>{'Authorization': 'Bearer token'},
        ),
      );

      expect(playerId, 7);
      expect(methodLog.single.method, VideoPlayerLinuxMethods.create);
      expect(methodLog.single.arguments, <String, Object?>{
        'sourceType': 'network',
        'uri': 'https://example.com/video.mp4',
        'asset': null,
        'packageName': null,
        'formatHint': 'hls',
        'httpHeaders': <String, String>{'Authorization': 'Bearer token'},
        'backBufferDurationMs': null,
      });
    });

    test(
      'createWithOptions forwards asset source with package and backBufferDurationMs',
      () async {
        methodHandlers[VideoPlayerLinuxMethods.create] = (_) =>
            <String, Object?>{'playerId': 3, 'textureId': 99};

        final int? playerId = await plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.asset,
              asset: 'assets/sample.mp4',
              package: 'media_pkg',
            ),
            viewType: VideoViewType.textureView,
            videoPlayerOptions: VideoPlayerOptions(backBufferDurationMs: 5000),
          ),
        );

        expect(playerId, 3);
        expect(methodLog.single.arguments, <String, Object?>{
          'sourceType': 'asset',
          'uri': null,
          'asset': 'assets/sample.mp4',
          'packageName': 'media_pkg',
          'formatHint': null,
          'httpHeaders': <String, String>{},
          'backBufferDurationMs': 5000,
        });
      },
    );

    test(
      'createWithOptions normalizes bare file path to file:// URI',
      () async {
        methodHandlers[VideoPlayerLinuxMethods.create] = (_) =>
            <String, Object?>{'playerId': 4, 'textureId': 4};

        final int? playerId = await plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.file,
              uri: '/tmp/my video.mp4',
            ),
            viewType: VideoViewType.textureView,
          ),
        );

        expect(playerId, 4);
        final args = methodLog.single.arguments as Map<Object?, Object?>;
        expect(args['sourceType'], 'file');
        expect(args['uri'], 'file:///tmp/my%20video.mp4');
      },
    );

    test('createWithOptions preserves valid file:// URI', () async {
      methodHandlers[VideoPlayerLinuxMethods.create] = (_) => <String, Object?>{
        'playerId': 5,
        'textureId': 5,
      };

      await plugin.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.file,
            uri: 'file:///tmp/clip.webm',
          ),
          viewType: VideoViewType.textureView,
        ),
      );

      final args = methodLog.single.arguments as Map<Object?, Object?>;
      expect(args['uri'], 'file:///tmp/clip.webm');
    });

    test('dispose sends playerId and removes tracked texture state', () async {
      methodHandlers[VideoPlayerLinuxMethods.create] = (_) => <String, Object?>{
        'playerId': 10,
        'textureId': 101,
      };

      await plugin.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.network,
            uri: 'https://example.com/a.mp4',
          ),
          viewType: VideoViewType.textureView,
        ),
      );

      await plugin.dispose(10);

      expect(methodLog.last.method, VideoPlayerLinuxMethods.dispose);
      expect(methodLog.last.arguments, <String, Object?>{'playerId': 10});
      expect(
        () => plugin.buildViewWithOptions(const VideoViewOptions(playerId: 10)),
        throwsStateError,
      );
    });
  });

  group('Playback control methods', () {
    test(
      'setLooping, play, pause, setVolume, setPlaybackSpeed, seekTo',
      () async {
        await plugin.setLooping(1, true);
        await plugin.play(1);
        await plugin.pause(1);
        await plugin.setVolume(1, 0.75);
        await plugin.setPlaybackSpeed(1, 1.5);
        await plugin.seekTo(1, const Duration(milliseconds: 12345));

        expect(methodLog, <Matcher>[
          isMethodCall(
            VideoPlayerLinuxMethods.setLooping,
            arguments: <String, Object?>{'playerId': 1, 'looping': true},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.play,
            arguments: <String, Object?>{'playerId': 1},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.pause,
            arguments: <String, Object?>{'playerId': 1},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.setVolume,
            arguments: <String, Object?>{'playerId': 1, 'volume': 0.75},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.setPlaybackSpeed,
            arguments: <String, Object?>{'playerId': 1, 'speed': 1.5},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.seekTo,
            arguments: <String, Object?>{'playerId': 1, 'positionMs': 12345},
          ),
        ]);
      },
    );

    test('getPosition returns Duration from native milliseconds', () async {
      methodHandlers[VideoPlayerLinuxMethods.getPosition] = (_) => 4250;

      final Duration position = await plugin.getPosition(2);
      expect(position, const Duration(milliseconds: 4250));
      expect(methodLog.single.arguments, <String, Object?>{'playerId': 2});
    });

    test('getPosition clamps negative or null native values to zero', () async {
      methodHandlers[VideoPlayerLinuxMethods.getPosition] = (_) => -100;
      expect(await plugin.getPosition(2), Duration.zero);

      methodHandlers[VideoPlayerLinuxMethods.getPosition] = (_) => null;
      expect(await plugin.getPosition(2), Duration.zero);
    });

    test(
      'setMixWithOthers, setAllowBackgroundPlayback, setPreventsDisplaySleep',
      () async {
        await plugin.setMixWithOthers(true);
        await plugin.setAllowBackgroundPlayback(true);
        await plugin.setPreventsDisplaySleepDuringVideoPlayback(9, false);

        expect(methodLog, <Matcher>[
          isMethodCall(
            VideoPlayerLinuxMethods.setMixWithOthers,
            arguments: <String, Object?>{'mixWithOthers': true},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.setAllowBackgroundPlayback,
            arguments: <String, Object?>{'allowBackgroundPlayback': true},
          ),
          isMethodCall(
            VideoPlayerLinuxMethods.setPreventsDisplaySleep,
            arguments: <String, Object?>{
              'playerId': 9,
              'preventsDisplaySleep': false,
            },
          ),
        ]);
      },
    );
  });

  group('Track selection methods', () {
    test('audio and video track support flags return true', () {
      expect(plugin.isAudioTrackSupportAvailable(), isTrue);
      expect(plugin.isVideoTrackSupportAvailable(), isTrue);
    });

    test('getAudioTracks parses native audio track maps', () async {
      methodHandlers[VideoPlayerLinuxMethods.getAudioTracks] = (_) =>
          <Map<String, Object?>>[
            <String, Object?>{
              'id': '0',
              'label': 'English Stereo',
              'language': 'en',
              'isSelected': true,
              'bitrate': 128000,
              'sampleRate': 48000,
              'channelCount': 2,
              'codec': 'aac',
            },
            <String, Object?>{
              'id': '1',
              'label': 'Spanish',
              'language': 'es',
              'isSelected': false,
            },
          ];

      final List<VideoAudioTrack> tracks = await plugin.getAudioTracks(3);
      expect(tracks, <VideoAudioTrack>[
        const VideoAudioTrack(
          id: '0',
          label: 'English Stereo',
          language: 'en',
          isSelected: true,
          bitrate: 128000,
          sampleRate: 48000,
          channelCount: 2,
          codec: 'aac',
        ),
        const VideoAudioTrack(
          id: '1',
          label: 'Spanish',
          language: 'es',
          isSelected: false,
        ),
      ]);
    });

    test('selectAudioTrack invokes native method with trackId', () async {
      await plugin.selectAudioTrack(3, '1');

      expect(methodLog.single.method, VideoPlayerLinuxMethods.selectAudioTrack);
      expect(methodLog.single.arguments, <String, Object?>{
        'playerId': 3,
        'trackId': '1',
      });
    });

    test('getVideoTracks parses native video track maps', () async {
      methodHandlers[VideoPlayerLinuxMethods.getVideoTracks] = (_) =>
          <Map<String, Object?>>[
            <String, Object?>{
              'id': '0',
              'isSelected': true,
              'width': 1920,
              'height': 1080,
              'bitrate': 4500000,
              'frameRate': 60.0,
              'codec': 'h264',
            },
          ];

      final List<VideoTrack> tracks = await plugin.getVideoTracks(3);
      expect(tracks, <VideoTrack>[
        const VideoTrack(
          id: '0',
          isSelected: true,
          label: '1080p',
          width: 1920,
          height: 1080,
          bitrate: 4500000,
          frameRate: 60,
          codec: 'h264',
        ),
      ]);
    });

    test('selectVideoTrack supports explicit track and null auto', () async {
      await plugin.selectVideoTrack(
        3,
        const VideoTrack(id: '0', isSelected: false),
      );
      await plugin.selectVideoTrack(3, null);

      expect(methodLog[0].method, VideoPlayerLinuxMethods.selectVideoTrack);
      expect(methodLog[0].arguments, <String, Object?>{
        'playerId': 3,
        'trackId': '0',
      });
      expect(methodLog[1].method, VideoPlayerLinuxMethods.selectVideoTrack);
      expect(methodLog[1].arguments, <String, Object?>{
        'playerId': 3,
        'trackId': null,
      });
    });
  });

  group('View rendering', () {
    test(
      'buildView and buildViewWithOptions return Texture with mapped textureId',
      () async {
        methodHandlers[VideoPlayerLinuxMethods.create] = (_) =>
            <String, Object?>{'playerId': 11, 'textureId': 777};

        await plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.network,
              uri: 'https://example.com/v.mp4',
            ),
            viewType: VideoViewType.textureView,
          ),
        );

        // ignore: deprecated_member_use
        final Widget legacyView = plugin.buildView(11);
        final Widget modernView = plugin.buildViewWithOptions(
          const VideoViewOptions(playerId: 11),
        );

        expect(legacyView, isA<Texture>());
        expect((legacyView as Texture).textureId, 777);
        expect(modernView, isA<Texture>());
        expect((modernView as Texture).textureId, 777);
      },
    );

    test('buildViewWithOptions throws StateError for unknown playerId', () {
      expect(
        () =>
            plugin.buildViewWithOptions(const VideoViewOptions(playerId: 999)),
        throwsStateError,
      );
    });
  });

  group('Diagnostics and renderer fallback API', () {
    test(
      'getDiagnostics returns typed VideoPlayerLinuxDiagnostics and caches it',
      () async {
        methodHandlers[VideoPlayerLinuxMethods.getDiagnostics] = (_) =>
            <String, Object?>{
              'playerId': 5,
              'textureId': 55,
              'rendererType': 'gl_texture',
              'fallbackReason': null,
              'gstreamerVersion': '1.28.9',
              'videoCodec': 'H.264',
              'audioCodec': 'AAC',
              'isLive': false,
              'hardwareAccelerated': true,
            };

        final VideoPlayerLinuxDiagnostics diag = await plugin.getDiagnostics(5);
        expect(
          diag,
          const VideoPlayerLinuxDiagnostics(
            playerId: 5,
            textureId: 55,
            rendererType: VideoPlayerLinuxRendererType.glTexture,
            gstreamerVersion: '1.28.9',
            videoCodec: 'H.264',
            audioCodec: 'AAC',
            hardwareAccelerated: true,
          ),
        );
        expect(plugin.lastKnownDiagnosticsFor(5), diag);
      },
    );

    test(
      'rendererFallback event notifies fallback stream without breaking VideoEvent stream',
      () async {
        methodHandlers[VideoPlayerLinuxMethods.create] = (_) =>
            <String, Object?>{'playerId': 6, 'textureId': 60};
        await plugin.createWithOptions(
          VideoCreationOptions(
            dataSource: DataSource(
              sourceType: DataSourceType.network,
              uri: 'https://example.com/test.mp4',
            ),
            viewType: VideoViewType.textureView,
          ),
        );

        final videoEvents = <VideoEvent>[];
        final fallbackEvents = <LinuxRendererFallbackEvent>[];

        final StreamSubscription<VideoEvent> videoSub = plugin
            .videoEventsFor(6)
            .listen(videoEvents.add);
        final StreamSubscription<LinuxRendererFallbackEvent> fallbackSub =
            plugin.rendererFallbackEventsFor(6).listen(fallbackEvents.add);

        fakeEventControllers[6]!.add(<String, Object?>{
          'event': 'rendererFallback',
          'fromRenderer': 'gl_texture',
          'toRenderer': 'pixel_buffer',
          'reason': 'EGL context sharing unavailable under Xvfb',
        });
        fakeEventControllers[6]!.add(<String, Object?>{
          'event': 'initialized',
          'duration': 10000,
          'width': 1280,
          'height': 720,
          'rotationCorrection': 0,
          'rendererType': 'pixel_buffer',
          'fallbackReason': 'EGL context sharing unavailable under Xvfb',
          'isLive': false,
          'videoCodec': 'VP9',
          'audioCodec': 'Opus',
          'hardwareAccelerated': false,
        });

        await pumpEventQueue();
        await videoSub.cancel();
        await fallbackSub.cancel();

        expect(fallbackEvents, <LinuxRendererFallbackEvent>[
          const LinuxRendererFallbackEvent(
            fromRenderer: VideoPlayerLinuxRendererType.glTexture,
            toRenderer: VideoPlayerLinuxRendererType.pixelBuffer,
            reason: 'EGL context sharing unavailable under Xvfb',
          ),
        ]);
        // rendererFallback must NOT pollute the VideoEvent stream.
        expect(videoEvents, <VideoEvent>[
          VideoEvent(
            eventType: VideoEventType.initialized,
            duration: const Duration(seconds: 10),
            size: const Size(1280, 720),
            rotationCorrection: 0,
          ),
        ]);
        expect(
          plugin.lastKnownDiagnosticsFor(6),
          const VideoPlayerLinuxDiagnostics(
            playerId: 6,
            textureId: 60,
            rendererType: VideoPlayerLinuxRendererType.pixelBuffer,
            fallbackReason: 'EGL context sharing unavailable under Xvfb',
            videoCodec: 'VP9',
            audioCodec: 'Opus',
          ),
        );
      },
    );
  });

  group('EventChannel stream mapping', () {
    test(
      'maps all VideoEventType variants and malformed events safely',
      () async {
        final events = <VideoEvent>[];
        final StreamSubscription<VideoEvent> sub = plugin
            .videoEventsFor(1)
            .listen(events.add);

        fakeEventControllers[1]!
          ..add(<String, Object?>{
            'event': 'initialized',
            'duration': 30000,
            'width': 1920,
            'height': 1080,
            'rotationCorrection': 90,
          })
          ..add(<String, Object?>{'event': 'bufferingStart'})
          ..add(<String, Object?>{
            'event': 'bufferingUpdate',
            'values': <Object?>[
              <int>[0, 5000],
              <int>[10000, 20000],
              <Object?>['bad', 'entry'],
            ],
          })
          ..add(<String, Object?>{'event': 'bufferingEnd'})
          ..add(<String, Object?>{
            'event': 'isPlayingStateUpdate',
            'isPlaying': true,
          })
          ..add(<String, Object?>{
            'event': 'isPlayingStateUpdate',
            'isPlaying': false,
          })
          ..add(<String, Object?>{'event': 'completed'})
          ..add(<String, Object?>{'event': 'futureUnknownEvent'})
          ..add('not-a-map-payload')
          ..add(42);

        await pumpEventQueue();
        await sub.cancel();

        expect(events, <VideoEvent>[
          VideoEvent(
            eventType: VideoEventType.initialized,
            duration: const Duration(seconds: 30),
            size: const Size(1920, 1080),
            rotationCorrection: 90,
          ),
          VideoEvent(eventType: VideoEventType.bufferingStart),
          VideoEvent(
            eventType: VideoEventType.bufferingUpdate,
            buffered: <DurationRange>[
              DurationRange(Duration.zero, const Duration(seconds: 5)),
              DurationRange(
                const Duration(seconds: 10),
                const Duration(seconds: 20),
              ),
            ],
          ),
          VideoEvent(eventType: VideoEventType.bufferingEnd),
          VideoEvent(
            eventType: VideoEventType.isPlayingStateUpdate,
            isPlaying: true,
          ),
          VideoEvent(
            eventType: VideoEventType.isPlayingStateUpdate,
            isPlaying: false,
          ),
          VideoEvent(eventType: VideoEventType.completed),
          VideoEvent(eventType: VideoEventType.unknown),
          VideoEvent(eventType: VideoEventType.unknown),
          VideoEvent(eventType: VideoEventType.unknown),
        ]);
      },
    );

    test(
      'propagates PlatformException errors and guarantees non-null message',
      () async {
        final errors = <Object>[];
        final StreamSubscription<VideoEvent> sub = plugin
            .videoEventsFor(2)
            .listen((_) {}, onError: errors.add);

        fakeEventControllers[2]!
          ..addError(
            PlatformException(
              code: VideoPlayerLinuxErrorCode.missingCodec,
              message: 'Missing H.265 decoder',
              details: <String, Object?>{
                'missingPlugins': <String>['H.265 (Main Profile) decoder'],
                'suggestedPackages': <String>['gstreamer1.0-libav'],
              },
            ),
          )
          ..addError(
            PlatformException(code: VideoPlayerLinuxErrorCode.playbackError),
          );

        await pumpEventQueue();
        await sub.cancel();

        expect(errors, hasLength(2));
        final first = errors[0] as PlatformException;
        expect(first.code, VideoPlayerLinuxErrorCode.missingCodec);
        expect(first.message, 'Missing H.265 decoder');

        final MissingCodecException? parsed = MissingCodecException.tryParse(
          first,
        );
        expect(parsed, isNotNull);
        expect(parsed!.missingPlugins, <String>[
          'H.265 (Main Profile) decoder',
        ]);
        expect(parsed.suggestedPackages, <String>['gstreamer1.0-libav']);

        final second = errors[1] as PlatformException;
        expect(second.code, VideoPlayerLinuxErrorCode.playbackError);
        expect(second.message, isNotNull);
        expect(second.message, isNotEmpty);
      },
    );
  });
}
