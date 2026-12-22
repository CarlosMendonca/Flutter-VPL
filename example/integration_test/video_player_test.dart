// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter_test/flutter_test.dart';
import 'package:integration_test/integration_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux_example/main.dart';
import 'package:video_player_linux_example/models/video_source.dart';
import 'package:video_player_linux_example/widgets/playback_controls.dart';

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

      await tester.tap(playPauseButton);
      await pumpUntilFound(find.text('Pause'));
      expect(find.text('Pause'), findsOneWidget);

      await tester.tap(playPauseButton);
      await pumpUntilFound(find.text('Play'));
      expect(find.text('Play'), findsOneWidget);

      await tester.pumpWidget(const SizedBox.shrink());
      await tester.pumpAndSettle();
    });
  });
}
