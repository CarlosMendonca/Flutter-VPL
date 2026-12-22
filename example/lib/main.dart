// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';
import 'dart:io';

import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';

import 'models/player_error.dart';
import 'models/video_source.dart';
import 'services/diagnostics_provider.dart';
import 'widgets/diagnostics_card.dart';
import 'widgets/error_banner.dart';
import 'widgets/playback_controls.dart';
import 'widgets/source_selector.dart';

void main() {
  runApp(const VideoPlayerExampleApp());
}

/// Example Flutter Linux application demonstrating `package:video_player`
/// powered by the federated `video_player_linux` plugin.
class VideoPlayerExampleApp extends StatelessWidget {
  /// Creates a [VideoPlayerExampleApp].
  const VideoPlayerExampleApp({
    this.diagnosticsProvider = const LinuxVideoDiagnosticsProvider(),
    this.initialTab = VideoSourceTab.network,
    this.fileExistsChecker,
    super.key,
  });

  /// Provider used to query renderer and GStreamer diagnostics.
  final VideoDiagnosticsProvider diagnosticsProvider;

  /// Initially selected source tab when the app launches.
  final VideoSourceTab initialTab;

  /// Optional file existence checker used by the Local File tab (primarily for
  /// tests).
  final bool Function(String path)? fileExistsChecker;

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Video Player Linux',
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(seedColor: Colors.blue),
        useMaterial3: true,
      ),
      home: VideoPlayerHomePage(
        diagnosticsProvider: diagnosticsProvider,
        initialTab: initialTab,
        fileExistsChecker: fileExistsChecker,
      ),
    );
  }
}

/// Main page hosting the video viewport, source selector, playback controls,
/// structured error banner, and Linux diagnostics card.
class VideoPlayerHomePage extends StatefulWidget {
  /// Creates a [VideoPlayerHomePage].
  const VideoPlayerHomePage({
    required this.diagnosticsProvider,
    required this.initialTab,
    this.fileExistsChecker,
    super.key,
  });

  /// Provider used to fetch player diagnostics.
  final VideoDiagnosticsProvider diagnosticsProvider;

  /// Initially selected source tab.
  final VideoSourceTab initialTab;

  /// Optional file existence checker for the Local File tab.
  final bool Function(String path)? fileExistsChecker;

  @override
  State<VideoPlayerHomePage> createState() => _VideoPlayerHomePageState();
}

class _VideoPlayerHomePageState extends State<VideoPlayerHomePage> {
  late VideoSourceTab _selectedTab;
  VideoPlayerController? _controller;
  VideoPlayerController Function()? _lastControllerFactory;
  StreamSubscription<LinuxRendererFallbackEvent>? _fallbackSubscription;
  PlayerErrorInfo? _error;
  VideoPlayerLinuxDiagnostics? _diagnostics;
  bool _isInitializing = false;
  bool _isLoadingDiagnostics = false;
  int _loadGeneration = 0;

  @override
  void initState() {
    super.initState();
    _selectedTab = widget.initialTab;
    switch (_selectedTab) {
      case VideoSourceTab.network:
        unawaited(
          _loadNetwork(Uri.parse(kDefaultNetworkVideoUrl), fromInitState: true),
        );
      case VideoSourceTab.asset:
        unawaited(_loadAsset(fromInitState: true));
      case VideoSourceTab.file:
        break;
    }
  }

  @override
  void dispose() {
    unawaited(_fallbackSubscription?.cancel());
    _fallbackSubscription = null;
    final VideoPlayerController? controller = _controller;
    if (controller != null) {
      controller.removeListener(_onControllerValueChanged);
      unawaited(controller.dispose());
    }
    super.dispose();
  }

  Future<void> _loadNetwork(Uri uri, {bool fromInitState = false}) {
    return _loadController(
      () => VideoPlayerController.networkUrl(uri),
      fromInitState: fromInitState,
    );
  }

  Future<void> _loadFile(String path) {
    return _loadController(() => VideoPlayerController.file(File(path)));
  }

  Future<void> _loadAsset({bool fromInitState = false}) {
    return _loadController(
      () => VideoPlayerController.asset(kBundledAssetPath),
      fromInitState: fromInitState,
    );
  }

  Future<void> _loadController(
    VideoPlayerController Function() controllerFactory, {
    bool fromInitState = false,
  }) async {
    final int generation = ++_loadGeneration;
    _lastControllerFactory = controllerFactory;

    unawaited(_fallbackSubscription?.cancel());
    _fallbackSubscription = null;

    final VideoPlayerController? previous = _controller;
    if (previous != null) {
      previous.removeListener(_onControllerValueChanged);
    }

    final VideoPlayerController next = controllerFactory();
    next.addListener(_onControllerValueChanged);
    if (fromInitState) {
      _controller = next;
      _error = null;
      _diagnostics = null;
      _isInitializing = true;
    } else {
      setState(() {
        _controller = next;
        _error = null;
        _diagnostics = null;
        _isInitializing = true;
      });
    }

    if (previous != null) {
      unawaited(previous.dispose());
    }

    try {
      await next.initialize();
      if (!mounted || generation != _loadGeneration) {
        return;
      }
      _subscribeToRendererFallback(next);
      setState(() {
        _isInitializing = false;
      });
      await _refreshDiagnostics();
    } catch (error) {
      if (!mounted || generation != _loadGeneration) {
        return;
      }
      setState(() {
        _isInitializing = false;
        _error = PlayerErrorInfo.fromObject(error);
      });
    }
  }

  void _subscribeToRendererFallback(VideoPlayerController controller) {
    unawaited(_fallbackSubscription?.cancel());
    _fallbackSubscription = widget.diagnosticsProvider
        .watchRendererFallback(controller)
        .listen((LinuxRendererFallbackEvent event) {
          if (!mounted || _controller != controller) {
            return;
          }
          final VideoPlayerLinuxDiagnostics? current = _diagnostics;
          setState(() {
            _diagnostics = VideoPlayerLinuxDiagnostics(
              playerId: current?.playerId ?? 0,
              textureId: current?.textureId ?? 0,
              rendererType: event.toRenderer,
              fallbackReason: event.reason,
              gstreamerVersion: current?.gstreamerVersion,
              videoCodec: current?.videoCodec,
              audioCodec: current?.audioCodec,
              isLive: current?.isLive ?? false,
            );
          });
        });
  }

  void _onControllerValueChanged() {
    final VideoPlayerController? controller = _controller;
    if (!mounted || controller == null) {
      return;
    }
    final VideoPlayerValue value = controller.value;
    if (value.hasError && _error == null && value.errorDescription != null) {
      setState(() {
        _error = PlayerErrorInfo.fromDescription(value.errorDescription!);
      });
    }
  }

  Future<void> _refreshDiagnostics() async {
    final VideoPlayerController? controller = _controller;
    if (controller == null || !controller.value.isInitialized) {
      return;
    }
    setState(() {
      _isLoadingDiagnostics = true;
    });
    final VideoPlayerLinuxDiagnostics? fetched = await widget
        .diagnosticsProvider
        .fetchDiagnostics(controller);
    if (!mounted || _controller != controller) {
      return;
    }
    setState(() {
      _diagnostics = fetched;
      _isLoadingDiagnostics = false;
    });
  }

  void _retryLastSource() {
    final VideoPlayerController Function()? factory = _lastControllerFactory;
    if (factory != null) {
      unawaited(_loadController(factory));
    }
  }

  @override
  Widget build(BuildContext context) {
    final VideoPlayerController? controller = _controller;

    return Scaffold(
      appBar: AppBar(
        title: const Text('Video Player Linux'),
        centerTitle: false,
      ),
      body: SingleChildScrollView(
        padding: const EdgeInsets.all(16),
        child: Center(
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 960),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                SourceSelector(
                  selectedTab: _selectedTab,
                  onTabChanged: (VideoSourceTab tab) {
                    setState(() {
                      _selectedTab = tab;
                    });
                  },
                  onLoadNetwork: (Uri uri) {
                    unawaited(_loadNetwork(uri));
                  },
                  onLoadFile: (String path) {
                    unawaited(_loadFile(path));
                  },
                  onLoadAsset: () {
                    unawaited(_loadAsset());
                  },
                  fileExistsChecker: widget.fileExistsChecker,
                ),
                const SizedBox(height: 16),
                if (_error != null) ...<Widget>[
                  PlayerErrorBanner(error: _error!, onRetry: _retryLastSource),
                  const SizedBox(height: 16),
                ],
                _VideoViewport(
                  controller: controller,
                  isInitializing: _isInitializing,
                ),
                const SizedBox(height: 16),
                if (controller != null) ...<Widget>[
                  PlaybackControls(controller: controller),
                  const SizedBox(height: 16),
                ],
                DiagnosticsCard(
                  diagnostics: _diagnostics,
                  isLoading: _isLoadingDiagnostics,
                  onRefresh: () {
                    unawaited(_refreshDiagnostics());
                  },
                ),
              ],
            ),
          ),
        ),
      ),
    );
  }
}

class _VideoViewport extends StatelessWidget {
  const _VideoViewport({
    required this.controller,
    required this.isInitializing,
  });

  final VideoPlayerController? controller;
  final bool isInitializing;

  @override
  Widget build(BuildContext context) {
    final VideoPlayerController? activeController = controller;

    return ClipRRect(
      borderRadius: BorderRadius.circular(12),
      child: ColoredBox(
        color: Colors.black,
        child: ConstrainedBox(
          constraints: const BoxConstraints(minHeight: 240, maxHeight: 480),
          child: Center(
            child: activeController == null
                ? const _ViewportPlaceholder(
                    message: 'Select a video source above to begin playback.',
                  )
                : ValueListenableBuilder<VideoPlayerValue>(
                    valueListenable: activeController,
                    builder:
                        (
                          BuildContext context,
                          VideoPlayerValue value,
                          Widget? child,
                        ) {
                          if (value.hasError) {
                            return const _ViewportPlaceholder(
                              icon: Icons.broken_image_outlined,
                              message: 'Unable to display video.',
                            );
                          }
                          if (!value.isInitialized || isInitializing) {
                            return const Padding(
                              padding: EdgeInsets.all(32),
                              child: CircularProgressIndicator(),
                            );
                          }
                          return Stack(
                            alignment: Alignment.center,
                            children: <Widget>[
                              AspectRatio(
                                aspectRatio: value.aspectRatio,
                                child: VideoPlayer(activeController),
                              ),
                              if (value.isBuffering)
                                const CircularProgressIndicator(),
                            ],
                          );
                        },
                  ),
          ),
        ),
      ),
    );
  }
}

class _ViewportPlaceholder extends StatelessWidget {
  const _ViewportPlaceholder({
    required this.message,
    this.icon = Icons.ondemand_video_outlined,
  });

  final String message;
  final IconData icon;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.all(32),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        children: <Widget>[
          Icon(icon, color: Colors.white54, size: 48),
          const SizedBox(height: 12),
          Text(
            message,
            style: Theme.of(
              context,
            ).textTheme.bodyMedium?.copyWith(color: Colors.white70),
            textAlign: TextAlign.center,
          ),
        ],
      ),
    );
  }
}
