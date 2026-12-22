// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:flutter/rendering.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:integration_test/integration_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_linux_example/main.dart';
import 'package:video_player_linux_example/models/video_source.dart';
import 'package:video_player_linux_example/widgets/playback_controls.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

final class _RgbaMean {
  const _RgbaMean({
    required this.r,
    required this.g,
    required this.b,
    required this.a,
  });

  final double r;
  final double g;
  final double b;
  final double a;

  String describe() {
    return '(${r.toStringAsFixed(1)}, ${g.toStringAsFixed(1)}, '
        '${b.toStringAsFixed(1)}, a=${a.toStringAsFixed(1)})';
  }
}

final class _CapturedFrameStats {
  const _CapturedFrameStats({
    required this.width,
    required this.height,
    required this.byteLength,
    required this.opaqueRatio,
    required this.nonBlackRatio,
    required this.nonWhiteRatio,
    required this.chromaticRatio,
    required this.redBar,
    required this.greenBar,
    required this.yellowBar,
    required this.blueBar,
    required this.magentaBar,
    required this.cyanBar,
  });

  final int width;
  final int height;
  final int byteLength;
  final double opaqueRatio;
  final double nonBlackRatio;
  final double nonWhiteRatio;
  final double chromaticRatio;
  final _RgbaMean redBar;
  final _RgbaMean greenBar;
  final _RgbaMean yellowBar;
  final _RgbaMean blueBar;
  final _RgbaMean magentaBar;
  final _RgbaMean cyanBar;

  bool get hasExpectedColorBars {
    return chromaticRatio >= 0.8 &&
        opaqueRatio >= 0.95 &&
        redBar.r >= 180 &&
        redBar.r - redBar.g >= 120 &&
        redBar.r - redBar.b >= 120 &&
        greenBar.g >= 160 &&
        greenBar.g - greenBar.r >= 100 &&
        greenBar.g - greenBar.b >= 100 &&
        blueBar.b >= 180 &&
        blueBar.b - blueBar.r >= 120 &&
        blueBar.b - blueBar.g >= 120;
  }

  String describe() {
    return 'frame=${width}x$height bytes=$byteLength '
        'opaque=${(opaqueRatio * 100).toStringAsFixed(1)}% '
        'nonBlack=${(nonBlackRatio * 100).toStringAsFixed(1)}% '
        'nonWhite=${(nonWhiteRatio * 100).toStringAsFixed(1)}% '
        'chromatic=${(chromaticRatio * 100).toStringAsFixed(1)}% '
        'bars=[R:${redBar.describe()}, G:${greenBar.describe()}, '
        'Y:${yellowBar.describe()}, B:${blueBar.describe()}, '
        'M:${magentaBar.describe()}, C:${cyanBar.describe()}]';
  }
}

_RgbaMean _averageRegionRgba(
  Uint8List rgba,
  int width,
  int height, {
  required double xStartFraction,
  required double xEndFraction,
  required double yStartFraction,
  required double yEndFraction,
}) {
  final int x0 = (width * xStartFraction).floor().clamp(0, width - 1);
  final int x1 = (width * xEndFraction).ceil().clamp(x0 + 1, width);
  final int y0 = (height * yStartFraction).floor().clamp(0, height - 1);
  final int y1 = (height * yEndFraction).ceil().clamp(y0 + 1, height);

  double rSum = 0;
  double gSum = 0;
  double bSum = 0;
  double aSum = 0;
  int count = 0;

  for (int y = y0; y < y1; y++) {
    final int rowOffset = y * width * 4;
    for (int x = x0; x < x1; x++) {
      final int offset = rowOffset + x * 4;
      rSum += rgba[offset];
      gSum += rgba[offset + 1];
      bSum += rgba[offset + 2];
      aSum += rgba[offset + 3];
      count++;
    }
  }

  if (count == 0) {
    return const _RgbaMean(r: 0, g: 0, b: 0, a: 0);
  }
  return _RgbaMean(
    r: rSum / count,
    g: gSum / count,
    b: bSum / count,
    a: aSum / count,
  );
}

Future<_CapturedFrameStats> _captureBoundaryFrame(GlobalKey boundaryKey) async {
  final RenderObject? renderObject = boundaryKey.currentContext
      ?.findRenderObject();
  expect(renderObject, isA<RenderRepaintBoundary>());
  final RenderRepaintBoundary boundary = renderObject! as RenderRepaintBoundary;

  final ui.Image image = await boundary.toImage();
  try {
    // Default ImageByteFormat is rawRgba (4 bytes per pixel).
    final ByteData? byteData = await image.toByteData();
    expect(byteData, isNotNull, reason: 'toByteData() returned null');

    final int width = image.width;
    final int height = image.height;
    final Uint8List rgba = byteData!.buffer.asUint8List(
      byteData.offsetInBytes,
      byteData.lengthInBytes,
    );
    final int totalPixels = width * height;
    int opaquePixels = 0;
    int nonBlackPixels = 0;
    int nonWhitePixels = 0;
    int chromaticPixels = 0;

    for (int i = 0; i < rgba.length; i += 4) {
      final int r = rgba[i];
      final int g = rgba[i + 1];
      final int b = rgba[i + 2];
      final int a = rgba[i + 3];

      if (a >= 250) {
        opaquePixels++;
      }
      if (r > 20 || g > 20 || b > 20) {
        nonBlackPixels++;
      }
      if (r < 235 || g < 235 || b < 235) {
        nonWhitePixels++;
      }
      final int maxChannel = math.max(r, math.max(g, b));
      final int minChannel = math.min(r, math.min(g, b));
      if (maxChannel - minChannel >= 60) {
        chromaticPixels++;
      }
    }

    // Sample the lower-middle band (y in [45%, 95%]) of each of the 6 vertical
    // color bars in assets/sample.webm (avoiding the top-left timestamp box).
    const double y0 = 0.45;
    const double y1 = 0.95;

    return _CapturedFrameStats(
      width: width,
      height: height,
      byteLength: rgba.length,
      opaqueRatio: totalPixels > 0 ? opaquePixels / totalPixels : 0,
      nonBlackRatio: totalPixels > 0 ? nonBlackPixels / totalPixels : 0,
      nonWhiteRatio: totalPixels > 0 ? nonWhitePixels / totalPixels : 0,
      chromaticRatio: totalPixels > 0 ? chromaticPixels / totalPixels : 0,
      redBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.04,
        xEndFraction: 0.13,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
      greenBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.2,
        xEndFraction: 0.3,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
      yellowBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.37,
        xEndFraction: 0.46,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
      blueBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.54,
        xEndFraction: 0.63,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
      magentaBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.7,
        xEndFraction: 0.79,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
      cyanBar: _averageRegionRgba(
        rgba,
        width,
        height,
        xStartFraction: 0.87,
        xEndFraction: 0.96,
        yStartFraction: y0,
        yEndFraction: y1,
      ),
    );
  } finally {
    image.dispose();
  }
}

void main() {
  final IntegrationTestWidgetsFlutterBinding binding =
      IntegrationTestWidgetsFlutterBinding.ensureInitialized();
  binding.framePolicy = LiveTestWidgetsFlutterBindingFramePolicy.fullyLive;

  group('video_player_linux integration tests', () {
    testWidgets(
      'bundled asset initializes, plays, seeks, adjusts volume/speed, pauses, '
      'and disposes cleanly',
      (WidgetTester tester) async {
        // Pump an initial frame so GTK's first-frame callback maps the window
        // before GStreamer preroll begins under headless xvfb-run.
        await tester.pumpWidget(const SizedBox.shrink());

        final controller = VideoPlayerController.asset(kBundledAssetPath);
        addTearDown(() async {
          if (controller.value.isInitialized) {
            await controller.pause();
          }
          await controller.dispose();
        });

        await controller.initialize();
        expect(controller.value.isInitialized, isTrue);
        expect(controller.value.hasError, isFalse);
        expect(controller.value.duration, greaterThan(Duration.zero));
        expect(controller.value.size.width, greaterThan(0));
        expect(controller.value.size.height, greaterThan(0));

        await tester.pumpWidget(
          MaterialApp(
            home: Scaffold(
              body: Center(
                child: AspectRatio(
                  aspectRatio: controller.value.aspectRatio,
                  child: VideoPlayer(controller),
                ),
              ),
            ),
          ),
        );
        await tester.pump();

        // Mute for headless CI environments without an active audio sink.
        await controller.setVolume(0);
        expect(controller.value.volume, closeTo(0.0, 0.001));

        await controller.setVolume(0.5);
        expect(controller.value.volume, closeTo(0.5, 0.001));

        await controller.setVolume(0);
        await controller.setLooping(true);
        expect(controller.value.isLooping, isTrue);

        await controller.play();
        await tester.pump(const Duration(milliseconds: 300));
        expect(controller.value.isPlaying, isTrue);

        await controller.setPlaybackSpeed(1.5);
        expect(controller.value.playbackSpeed, closeTo(1.5, 0.001));

        const Duration targetPosition = Duration(milliseconds: 500);
        await controller.seekTo(targetPosition);
        await tester.pump(const Duration(milliseconds: 200));

        final Duration? currentPosition = await controller.position;
        expect(currentPosition, isNotNull);
        expect(currentPosition!, greaterThanOrEqualTo(Duration.zero));
        expect(currentPosition, lessThanOrEqualTo(controller.value.duration));

        await controller.pause();
        await tester.pump();
        expect(controller.value.isPlaying, isFalse);

        // Unmount before explicit dispose to verify clean teardown.
        await tester.pumpWidget(const SizedBox.shrink());
        await tester.pump();
      },
    );

    testWidgets('example app boots with bundled asset and toggles play/pause', (
      WidgetTester tester,
    ) async {
      Future<void> pumpUntilFound(
        Finder finder, {
        Duration timeout = const Duration(seconds: 3),
        Duration step = const Duration(milliseconds: 50),
      }) async {
        final DateTime deadline = DateTime.now().add(timeout);
        while (finder.evaluate().isEmpty && DateTime.now().isBefore(deadline)) {
          await tester.pump(step);
        }
      }

      await tester.pumpWidget(
        const VideoPlayerExampleApp(initialTab: VideoSourceTab.asset),
      );

      // Wait for GStreamer pipeline preroll under headless xvfb-run.
      await pumpUntilFound(
        find.byType(VideoPlayer),
        timeout: const Duration(seconds: 10),
        step: const Duration(milliseconds: 100),
      );

      expect(find.byType(VideoPlayer), findsOneWidget);

      final Finder playPauseButton = find.byKey(PlaybackControls.playPauseKey);
      expect(playPauseButton, findsOneWidget);
      await tester.ensureVisible(playPauseButton);
      await tester.pump();

      await tester.tap(playPauseButton);
      await pumpUntilFound(find.text('Pause'));
      expect(find.text('Pause'), findsOneWidget);

      await tester.tap(playPauseButton);
      await pumpUntilFound(find.text('Play'));
      expect(find.text('Play'), findsOneWidget);

      await tester.pumpWidget(const SizedBox.shrink());
      await tester.pumpAndSettle();
    });

    testWidgets(
      'renders accurate chromatic video pixels matching sample.webm color bars',
      (WidgetTester tester) async {
        // Pump an initial frame so GTK's first-frame callback maps the window
        // before GStreamer preroll begins under headless xvfb-run.
        await tester.pumpWidget(const SizedBox.shrink());

        final VideoPlayerController controller = VideoPlayerController.asset(
          kBundledAssetPath,
        );
        addTearDown(() async {
          if (controller.value.isInitialized) {
            await controller.pause();
          }
          await controller.dispose();
        });

        await controller.initialize();
        expect(controller.value.isInitialized, isTrue);
        expect(controller.value.hasError, isFalse);
        expect(controller.value.duration, greaterThan(Duration.zero));
        expect(controller.value.size, const Size(320, 180));

        await controller.setVolume(0);
        await controller.setLooping(true);

        final GlobalKey repaintBoundaryKey = GlobalKey();
        await tester.pumpWidget(
          MaterialApp(
            home: Scaffold(
              backgroundColor: Colors.black,
              body: Center(
                child: RepaintBoundary(
                  key: repaintBoundaryKey,
                  child: SizedBox(
                    width: 320,
                    height: 180,
                    child: VideoPlayer(controller),
                  ),
                ),
              ),
            ),
          ),
        );
        await tester.pump();

        await controller.play();

        // Allow GStreamer to decode/upload real frames and any lazy GL probe
        // fallback to settle before sampling the rendered Texture widget.
        _CapturedFrameStats? captured;
        final DateTime deadline = DateTime.now().add(
          const Duration(seconds: 4),
        );
        while (DateTime.now().isBefore(deadline)) {
          await tester.pump(const Duration(milliseconds: 100));
          final _CapturedFrameStats frame = await _captureBoundaryFrame(
            repaintBoundaryKey,
          );
          captured = frame;
          if (frame.hasExpectedColorBars) {
            break;
          }
        }

        expect(captured, isNotNull);
        final _CapturedFrameStats stats = captured!;
        final VideoPlayerPlatform platform = VideoPlayerPlatform.instance;
        expect(platform, isA<VideoPlayerLinux>());
        final VideoPlayerLinux linuxPlatform = platform as VideoPlayerLinux;
        // ignore: invalid_use_of_visible_for_testing_member
        final int playerId = controller.playerId;
        final VideoPlayerLinuxDiagnostics diagnostics = await linuxPlatform
            .getDiagnostics(playerId);

        final String contextInfo =
            '${stats.describe()} '
            'renderer=${diagnostics.rendererType.wireValue} '
            'fallbackReason=${diagnostics.fallbackReason}';

        expect(stats.width, 320, reason: contextInfo);
        expect(stats.height, 180, reason: contextInfo);
        expect(stats.byteLength, 320 * 180 * 4, reason: contextInfo);

        // Reject empty, transparent, all-black, all-white, or monochrome
        // glyph-atlas textures.
        expect(
          stats.opaqueRatio,
          greaterThanOrEqualTo(0.95),
          reason: contextInfo,
        );
        expect(
          stats.nonBlackRatio,
          greaterThanOrEqualTo(0.9),
          reason: contextInfo,
        );
        expect(
          stats.nonWhiteRatio,
          greaterThanOrEqualTo(0.9),
          reason: contextInfo,
        );
        expect(
          stats.chromaticRatio,
          greaterThanOrEqualTo(0.8),
          reason:
              'Expected vivid chromatic video pixels (not monochrome glyph '
              'atlas or blank texture): $contextInfo',
        );

        // Verify all 6 vertical RGB color bars in sample.webm (Red, Green,
        // Yellow, Blue, Magenta, Cyan) to catch channel swaps and texture
        // corruption.
        expect(stats.redBar.r, greaterThanOrEqualTo(180), reason: contextInfo);
        expect(
          stats.redBar.r - stats.redBar.g,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );
        expect(
          stats.redBar.r - stats.redBar.b,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );

        expect(
          stats.greenBar.g,
          greaterThanOrEqualTo(160),
          reason: contextInfo,
        );
        expect(
          stats.greenBar.g - stats.greenBar.r,
          greaterThanOrEqualTo(100),
          reason: contextInfo,
        );
        expect(
          stats.greenBar.g - stats.greenBar.b,
          greaterThanOrEqualTo(100),
          reason: contextInfo,
        );

        expect(
          stats.yellowBar.r,
          greaterThanOrEqualTo(160),
          reason: contextInfo,
        );
        expect(
          stats.yellowBar.g,
          greaterThanOrEqualTo(160),
          reason: contextInfo,
        );
        expect(
          stats.yellowBar.r - stats.yellowBar.b,
          greaterThanOrEqualTo(100),
          reason: contextInfo,
        );
        expect(
          stats.yellowBar.g - stats.yellowBar.b,
          greaterThanOrEqualTo(100),
          reason: contextInfo,
        );

        expect(stats.blueBar.b, greaterThanOrEqualTo(180), reason: contextInfo);
        expect(
          stats.blueBar.b - stats.blueBar.r,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );
        expect(
          stats.blueBar.b - stats.blueBar.g,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );

        expect(
          stats.magentaBar.r,
          greaterThanOrEqualTo(160),
          reason: contextInfo,
        );
        expect(
          stats.magentaBar.b,
          greaterThanOrEqualTo(160),
          reason: contextInfo,
        );
        expect(
          stats.magentaBar.r - stats.magentaBar.g,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );
        expect(
          stats.magentaBar.b - stats.magentaBar.g,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );

        expect(stats.cyanBar.g, greaterThanOrEqualTo(160), reason: contextInfo);
        expect(stats.cyanBar.b, greaterThanOrEqualTo(160), reason: contextInfo);
        expect(
          stats.cyanBar.g - stats.cyanBar.r,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );
        expect(
          stats.cyanBar.b - stats.cyanBar.r,
          greaterThanOrEqualTo(120),
          reason: contextInfo,
        );

        // Verify native renderer diagnostics match active rendering mode.
        expect(diagnostics.playerId, playerId, reason: contextInfo);
        expect(
          diagnostics.textureId,
          greaterThanOrEqualTo(0),
          reason: contextInfo,
        );
        expect(
          diagnostics.rendererType,
          anyOf(
            VideoPlayerLinuxRendererType.glTexture,
            VideoPlayerLinuxRendererType.pixelBuffer,
          ),
          reason: contextInfo,
        );
        final String? rendererEnv = Platform
            .environment['VIDEO_PLAYER_LINUX_RENDERER']
            ?.trim()
            .toLowerCase();
        if (rendererEnv == 'software') {
          expect(
            diagnostics.rendererType,
            VideoPlayerLinuxRendererType.pixelBuffer,
            reason: contextInfo,
          );
          expect(diagnostics.fallbackReason, isNotNull, reason: contextInfo);
          expect(diagnostics.fallbackReason, isNotEmpty, reason: contextInfo);
        }

        await controller.pause();
        await tester.pumpWidget(const SizedBox.shrink());
        await tester.pump();
      },
    );
  });
}
