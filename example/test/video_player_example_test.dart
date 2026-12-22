// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_linux_example/main.dart';
import 'package:video_player_linux_example/models/video_source.dart';
import 'package:video_player_linux_example/widgets/diagnostics_card.dart';
import 'package:video_player_linux_example/widgets/error_banner.dart';
import 'package:video_player_linux_example/widgets/playback_controls.dart';
import 'package:video_player_linux_example/widgets/source_selector.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fake_video_player_platform.dart';

void main() {
  late FakeVideoPlayerPlatform fakePlatform;
  late FakeDiagnosticsProvider fakeDiagnostics;

  setUp(() {
    fakePlatform = FakeVideoPlayerPlatform(
      initialBuffered: <DurationRange>[
        DurationRange(Duration.zero, const Duration(seconds: 45)),
      ],
    );
    VideoPlayerPlatform.instance = fakePlatform;
    fakeDiagnostics = FakeDiagnosticsProvider(
      diagnostics: const VideoPlayerLinuxDiagnostics(
        playerId: 1,
        textureId: 42,
        rendererType: VideoPlayerLinuxRendererType.glTexture,
        gstreamerVersion: '1.28.9',
        videoCodec: 'H.264 / AVC',
        audioCodec: 'AAC',
        hardwareAccelerated: true,
      ),
    );
  });

  tearDown(() {
    fakePlatform.closeAll();
    fakeDiagnostics.close();
  });

  Future<void> pumpApp(
    WidgetTester tester, {
    VideoSourceTab initialTab = VideoSourceTab.network,
    bool Function(String path)? fileExistsChecker,
  }) async {
    // Use a desktop-sized test viewport matching typical Linux desktop windows.
    tester.view.physicalSize = const Size(1280, 1400);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

    await tester.pumpWidget(
      VideoPlayerExampleApp(
        diagnosticsProvider: fakeDiagnostics,
        initialTab: initialTab,
        fileExistsChecker: fileExistsChecker,
      ),
    );
    await tester.pumpAndSettle();
  }

  Future<void> unmountApp(WidgetTester tester) async {
    await tester.pumpWidget(const SizedBox.shrink());
    await tester.pumpAndSettle();
  }

  testWidgets('renders initial state with initialized network video', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    expect(find.text('Video Player Linux'), findsOneWidget);
    expect(find.byType(VideoPlayer), findsOneWidget);
    expect(find.byType(SourceSelector), findsOneWidget);
    expect(find.byType(PlaybackControls), findsOneWidget);
    expect(find.byType(DiagnosticsCard), findsOneWidget);
    expect(find.byType(PlayerErrorBanner), findsNothing);

    final FakePlayerRecord? player = fakePlatform.latestPlayer;
    expect(player, isNotNull);
    expect(player!.dataSource.sourceType, DataSourceType.network);
    expect(player.dataSource.uri, kDefaultNetworkVideoUrl);
    expect(player.isPlaying, isFalse);

    // Position and duration labels are rendered.
    expect(find.text('00:00'), findsOneWidget);
    expect(find.text('02:00'), findsOneWidget);

    await unmountApp(tester);
  });

  testWidgets('play and pause button toggles playback', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    final Finder playPauseButton = find.byKey(PlaybackControls.playPauseKey);
    expect(playPauseButton, findsOneWidget);

    // Initially paused -> tap to play.
    await tester.tap(playPauseButton);
    await tester.pump();

    expect(fakePlatform.latestPlayer!.isPlaying, isTrue);

    // Tap again to pause.
    await tester.tap(playPauseButton);
    await tester.pump();

    expect(fakePlatform.latestPlayer!.isPlaying, isFalse);

    await unmountApp(tester);
  });

  testWidgets('volume slider and mute toggle update controller volume', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    final Finder muteButton = find.byKey(PlaybackControls.muteToggleKey);
    final Finder volumeSlider = find.byKey(PlaybackControls.volumeSliderKey);

    expect(muteButton, findsOneWidget);
    expect(volumeSlider, findsOneWidget);
    expect(fakePlatform.latestPlayer!.volume, closeTo(1.0, 0.01));

    // Toggle mute on -> volume becomes 0.0.
    await tester.tap(muteButton);
    await tester.pump();
    expect(fakePlatform.latestPlayer!.volume, closeTo(0.0, 0.01));

    // Toggle mute off -> volume restores to 1.0.
    await tester.tap(muteButton);
    await tester.pump();
    expect(fakePlatform.latestPlayer!.volume, closeTo(1.0, 0.01));

    // Drag volume slider toward the middle.
    await tester.drag(volumeSlider, const Offset(-60, 0));
    await tester.pump();
    expect(fakePlatform.latestPlayer!.volume, lessThan(1.0));
    expect(fakePlatform.latestPlayer!.volume, greaterThanOrEqualTo(0.0));

    await unmountApp(tester);
  });

  testWidgets('playback speed selector switches between 0.5x, 1.0x, 1.5x, 2.0x', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    // Start playback so VideoPlayerController forwards setPlaybackSpeed to platform.
    await tester.tap(find.byKey(PlaybackControls.playPauseKey));
    await tester.pump();

    for (final (double speed, String label) in const <(double, String)>[
      (0.5, '0.5x'),
      (1.5, '1.5x'),
      (2.0, '2.0x'),
      (1.0, '1.0x'),
    ]) {
      final Finder chip = find.text(label);
      expect(chip, findsOneWidget);
      await tester.tap(chip);
      await tester.pump();
      expect(fakePlatform.latestPlayer!.playbackSpeed, closeTo(speed, 0.001));
    }

    // Pause before unmounting to stop periodic position polling cleanly.
    await tester.tap(find.byKey(PlaybackControls.playPauseKey));
    await tester.pump();
    await unmountApp(tester);
  });

  testWidgets('loop switch toggles looping on platform', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    final Finder loopSwitch = find.byKey(PlaybackControls.loopSwitchKey);
    expect(loopSwitch, findsOneWidget);
    expect(fakePlatform.latestPlayer!.isLooping, isFalse);

    await tester.tap(loopSwitch);
    await tester.pump();
    expect(fakePlatform.latestPlayer!.isLooping, isTrue);

    await tester.tap(loopSwitch);
    await tester.pump();
    expect(fakePlatform.latestPlayer!.isLooping, isFalse);

    await unmountApp(tester);
  });

  testWidgets('seek bar seeks to tapped position and displays buffered range', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    final Finder seekSlider = find.byKey(PlaybackControls.seekSliderKey);
    expect(seekSlider, findsOneWidget);
    expect(find.byKey(PlaybackControls.bufferedBarKey), findsOneWidget);

    // Tap near the center of the seek bar (~50% of 120s = ~60s).
    final Offset center = tester.getCenter(seekSlider);
    await tester.tapAt(center);
    await tester.pump();

    expect(
      fakePlatform.latestPlayer!.position.inSeconds,
      inInclusiveRange(45, 75),
    );

    await unmountApp(tester);
  });

  testWidgets(
    'renders missing_codec error banner with plugins and distro hints',
    (WidgetTester tester) async {
      fakePlatform.errorOnNextEventStream = PlatformException(
        code: VideoPlayerLinuxErrorCode.missingCodec,
        message: 'Missing GStreamer decoder for video/x-h265.',
        details: <String, Object?>{
          'gstreamerDomain': 'gst-core-error-quark',
          'gstreamerCode': 12,
          'missingPlugins': <String>['H.265 (Main Profile) decoder'],
          'suggestedPackages': <String>[
            'gstreamer1.0-libav',
            'gstreamer1.0-plugins-bad',
          ],
          'rendererType': 'gl_texture',
          'sourceUri': kDefaultNetworkVideoUrl,
        },
      );

      await pumpApp(tester);

      expect(find.byType(PlayerErrorBanner), findsOneWidget);
      expect(find.text('Missing GStreamer Codec'), findsOneWidget);
      expect(find.text(VideoPlayerLinuxErrorCode.missingCodec), findsOneWidget);
      expect(
        find.textContaining('Missing GStreamer decoder for video/x-h265.'),
        findsOneWidget,
      );
      expect(
        find.textContaining('H.265 (Main Profile) decoder'),
        findsOneWidget,
      );
      expect(find.textContaining('gstreamer1.0-libav'), findsWidgets);
      expect(find.textContaining('gstreamer1.0-plugins-bad'), findsWidgets);
      expect(
        find.text(
          'sudo apt install gstreamer1.0-libav gstreamer1.0-plugins-bad',
        ),
        findsOneWidget,
      );
      expect(find.text('Gentoo'), findsOneWidget);
      expect(
        find.text(
          'emerge --ask media-libs/gst-plugins-good media-libs/gst-plugins-bad '
          'media-libs/gst-plugins-ugly media-plugins/gst-plugins-libav',
        ),
        findsOneWidget,
      );
      expect(find.text('NixOS'), findsOneWidget);
      expect(find.textContaining('gst_all_1.gst-plugins-good'), findsOneWidget);
      expect(find.textContaining('GST_PLUGIN_SYSTEM_PATH_1_0'), findsOneWidget);

      await unmountApp(tester);
    },
  );

  testWidgets(
    'renders native distro-prefixed missing_codec suggestedPackages cleanly',
    (WidgetTester tester) async {
      const String aptSuggestion =
          'apt: gstreamer1.0-libav gstreamer1.0-plugins-ugly '
          'gstreamer1.0-plugins-bad';
      const String dnfSuggestion =
          'dnf: gstreamer1-plugin-libav gstreamer1-plugins-ugly-free '
          'gstreamer1-plugins-bad-free';
      const String emergeSuggestion =
          'emerge: media-plugins/gst-plugins-libav '
          'media-libs/gst-plugins-ugly media-libs/gst-plugins-bad';
      const String nixSuggestion =
          'nix: gst_all_1.gst-libav gst_all_1.gst-plugins-ugly '
          'gst_all_1.gst-plugins-bad';
      fakePlatform.errorOnNextEventStream = PlatformException(
        code: VideoPlayerLinuxErrorCode.missingCodec,
        message: 'Missing required GStreamer plugin(s): H.264 decoder.',
        details: <String, Object?>{
          'gstreamerDomain': 'gst-core-error-quark',
          'gstreamerCode': 12,
          'missingPlugins': <String>['H.264 decoder'],
          'suggestedPackages': <String>[
            aptSuggestion,
            dnfSuggestion,
            'pacman: gst-libav gst-plugins-ugly gst-plugins-bad',
            emergeSuggestion,
            nixSuggestion,
            'flatpak: org.freedesktop.Platform.ffmpeg-full',
          ],
          'rendererType': 'gl_texture',
          'sourceUri': kDefaultNetworkVideoUrl,
        },
      );

      await pumpApp(tester);

      expect(find.byType(PlayerErrorBanner), findsOneWidget);
      expect(
        find.text(
          'sudo apt install gstreamer1.0-libav gstreamer1.0-plugins-ugly '
          'gstreamer1.0-plugins-bad',
        ),
        findsOneWidget,
      );
      expect(
        find.text(
          'sudo dnf install gstreamer1-plugin-libav '
          'gstreamer1-plugins-ugly-free gstreamer1-plugins-bad-free',
        ),
        findsOneWidget,
      );
      expect(
        find.text('sudo pacman -S gst-libav gst-plugins-ugly gst-plugins-bad'),
        findsOneWidget,
      );
      expect(find.text('Gentoo'), findsOneWidget);
      expect(
        find.text(
          'emerge --ask media-plugins/gst-plugins-libav '
          'media-libs/gst-plugins-ugly media-libs/gst-plugins-bad',
        ),
        findsOneWidget,
      );
      expect(find.text('NixOS'), findsOneWidget);
      expect(
        find.text(
          'Add gst_all_1.gst-libav gst_all_1.gst-plugins-ugly '
          'gst_all_1.gst-plugins-bad to your Nix shell/environment '
          '(with GST_PLUGIN_SYSTEM_PATH_1_0)',
        ),
        findsOneWidget,
      );
      expect(
        find.text('flatpak install org.freedesktop.Platform.ffmpeg-full'),
        findsOneWidget,
      );
      // Ensure distro prefixes are not mangled into `sudo apt install apt: ...`.
      expect(find.textContaining('sudo apt install apt:'), findsNothing);
      expect(find.textContaining('sudo apt install emerge:'), findsNothing);
      expect(find.textContaining('sudo apt install nix:'), findsNothing);

      await unmountApp(tester);
    },
  );

  testWidgets(
    'diagnostics card renders GL hardware and software fallback states',
    (WidgetTester tester) async {
      await pumpApp(tester);

      expect(find.byType(DiagnosticsCard), findsOneWidget);
      expect(find.textContaining('gl_texture'), findsOneWidget);
      expect(find.textContaining('1.28.9'), findsOneWidget);
      expect(find.textContaining('H.264 / AVC'), findsOneWidget);
      expect(find.textContaining('AAC'), findsOneWidget);
      expect(find.text('Hardware'), findsOneWidget);

      // Switch diagnostics to software pixel-buffer fallback and refresh.
      fakeDiagnostics.diagnostics = const VideoPlayerLinuxDiagnostics(
        playerId: 1,
        textureId: 42,
        rendererType: VideoPlayerLinuxRendererType.pixelBuffer,
        fallbackReason: 'VIDEO_PLAYER_LINUX_RENDERER=software requested',
        gstreamerVersion: '1.28.9',
        videoCodec: 'VP8',
        audioCodec: 'Opus',
      );

      await tester.tap(find.byKey(DiagnosticsCard.refreshKey));
      await tester.pumpAndSettle();

      expect(find.textContaining('pixel_buffer'), findsOneWidget);
      expect(
        find.textContaining('VIDEO_PLAYER_LINUX_RENDERER=software requested'),
        findsOneWidget,
      );
      expect(find.textContaining('VP8'), findsOneWidget);
      expect(find.textContaining('Opus'), findsOneWidget);
      expect(find.text('Software'), findsOneWidget);

      await unmountApp(tester);
    },
  );

  testWidgets(
    'source selector validates local file paths and loads bundled asset',
    (WidgetTester tester) async {
      await pumpApp(
        tester,
        fileExistsChecker: (String path) => path == '/tmp/existing.mp4',
      );

      // Switch to Local File tab and enter a non-existent path.
      await tester.tap(find.text('Local File'));
      await tester.pumpAndSettle();

      await tester.enterText(
        find.byKey(SourceSelector.filePathFieldKey),
        '/tmp/missing.mp4',
      );
      await tester.tap(find.byKey(SourceSelector.loadButtonKey));
      await tester.pumpAndSettle();

      expect(find.textContaining('File not found'), findsOneWidget);

      // Enter an existing path and load.
      await tester.enterText(
        find.byKey(SourceSelector.filePathFieldKey),
        '/tmp/existing.mp4',
      );
      await tester.tap(find.byKey(SourceSelector.loadButtonKey));
      await tester.pumpAndSettle();

      expect(
        fakePlatform.latestPlayer!.dataSource.sourceType,
        DataSourceType.file,
      );
      expect(
        fakePlatform.latestPlayer!.dataSource.uri,
        Uri.file('/tmp/existing.mp4').toString(),
      );

      // Switch to Bundled Asset tab and load assets/sample.webm.
      await tester.tap(find.text('Bundled Asset'));
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(SourceSelector.loadButtonKey));
      await tester.pumpAndSettle();

      expect(
        fakePlatform.latestPlayer!.dataSource.sourceType,
        DataSourceType.asset,
      );
      expect(fakePlatform.latestPlayer!.dataSource.asset, kBundledAssetPath);

      await unmountApp(tester);
    },
  );

  testWidgets('diagnostics card updates live on renderer fallback event', (
    WidgetTester tester,
  ) async {
    await pumpApp(tester);

    expect(find.textContaining('gl_texture'), findsOneWidget);
    expect(find.text('Hardware'), findsOneWidget);

    fakeDiagnostics.emitRendererFallback(
      const LinuxRendererFallbackEvent(
        fromRenderer: VideoPlayerLinuxRendererType.glTexture,
        toRenderer: VideoPlayerLinuxRendererType.pixelBuffer,
        reason: 'EGL context creation failed on headless display',
      ),
    );
    await tester.pumpAndSettle();

    expect(find.textContaining('pixel_buffer'), findsOneWidget);
    expect(
      find.textContaining('EGL context creation failed on headless display'),
      findsOneWidget,
    );
    expect(find.text('Software'), findsOneWidget);

    await unmountApp(tester);
  });
}
