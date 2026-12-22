// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';
import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';

/// Full playback control bar for a [VideoPlayerController], including
/// play/pause, buffered seek bar, volume slider with mute toggle, playback
/// speed selector (`0.5x`, `1.0x`, `1.5x`, `2.0x`), and loop switch.
class PlaybackControls extends StatefulWidget {
  /// Creates a [PlaybackControls] bar bound to [controller].
  const PlaybackControls({required this.controller, super.key});

  /// Key for the play/pause toggle button.
  static const Key playPauseKey = Key('playback-play-pause-button');

  /// Key for the seek slider.
  static const Key seekSliderKey = Key('playback-seek-slider');

  /// Key for the buffered progress indicator track.
  static const Key bufferedBarKey = Key('playback-buffered-bar');

  /// Key for the mute toggle button.
  static const Key muteToggleKey = Key('playback-mute-toggle-button');

  /// Key for the volume slider.
  static const Key volumeSliderKey = Key('playback-volume-slider');

  /// Key for the loop switch.
  static const Key loopSwitchKey = Key('playback-loop-switch');

  /// Supported playback speeds shown in the selector.
  static const List<double> supportedSpeeds = <double>[0.5, 1, 1.5, 2];

  /// The [VideoPlayerController] controlled by this widget.
  final VideoPlayerController controller;

  @override
  State<PlaybackControls> createState() => _PlaybackControlsState();
}

class _PlaybackControlsState extends State<PlaybackControls> {
  double _lastNonZeroVolume = 1;
  double? _scrubValueMs;

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<VideoPlayerValue>(
      valueListenable: widget.controller,
      builder: (BuildContext context, VideoPlayerValue value, Widget? child) {
        final bool enabled = value.isInitialized && !value.hasError;
        final double durationMs = math.max(
          value.duration.inMilliseconds.toDouble(),
          0,
        );
        final double rawPositionMs =
            _scrubValueMs ?? value.position.inMilliseconds.toDouble();
        final double clampedPositionMs = durationMs > 0
            ? rawPositionMs.clamp(0.0, durationMs)
            : 0.0;
        final Duration displayPosition = Duration(
          milliseconds: clampedPositionMs.round(),
        );

        return Card(
          margin: EdgeInsets.zero,
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                _SeekBarSection(
                  enabled: enabled && durationMs > 0,
                  durationMs: durationMs,
                  positionMs: clampedPositionMs,
                  displayPosition: displayPosition,
                  totalDuration: value.duration,
                  buffered: value.buffered,
                  onChanged: (double ms) {
                    setState(() {
                      _scrubValueMs = ms;
                    });
                  },
                  onChangeEnd: (double ms) {
                    setState(() {
                      _scrubValueMs = null;
                    });
                    unawaited(
                      widget.controller.seekTo(
                        Duration(milliseconds: ms.round()),
                      ),
                    );
                  },
                ),
                const SizedBox(height: 12),
                Wrap(
                  spacing: 16,
                  runSpacing: 12,
                  crossAxisAlignment: WrapCrossAlignment.center,
                  alignment: WrapAlignment.spaceBetween,
                  children: <Widget>[
                    Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        FilledButton.icon(
                          key: PlaybackControls.playPauseKey,
                          onPressed: enabled ? _togglePlayPause : null,
                          icon: Icon(
                            value.isPlaying ? Icons.pause : Icons.play_arrow,
                          ),
                          label: Text(value.isPlaying ? 'Pause' : 'Play'),
                        ),
                        const SizedBox(width: 12),
                        IconButton(
                          key: PlaybackControls.muteToggleKey,
                          tooltip: value.volume == 0 ? 'Unmute' : 'Mute',
                          onPressed: enabled ? _toggleMute : null,
                          icon: Icon(_volumeIcon(value.volume)),
                        ),
                        SizedBox(
                          width: 140,
                          child: Slider(
                            key: PlaybackControls.volumeSliderKey,
                            value: value.volume.clamp(0.0, 1.0),
                            onChanged: enabled ? _onVolumeChanged : null,
                          ),
                        ),
                      ],
                    ),
                    Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Text(
                          'Speed:',
                          style: Theme.of(context).textTheme.labelLarge,
                        ),
                        const SizedBox(width: 8),
                        Wrap(
                          spacing: 6,
                          children: <Widget>[
                            for (final double speed
                                in PlaybackControls.supportedSpeeds)
                              ChoiceChip(
                                label: Text('${speed}x'),
                                selected:
                                    (value.playbackSpeed - speed).abs() < 0.01,
                                onSelected: enabled
                                    ? (bool selected) {
                                        if (selected) {
                                          unawaited(
                                            widget.controller.setPlaybackSpeed(
                                              speed,
                                            ),
                                          );
                                        }
                                      }
                                    : null,
                              ),
                          ],
                        ),
                      ],
                    ),
                    Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Text(
                          'Loop',
                          style: Theme.of(context).textTheme.labelLarge,
                        ),
                        const SizedBox(width: 4),
                        Switch(
                          key: PlaybackControls.loopSwitchKey,
                          value: value.isLooping,
                          onChanged: enabled
                              ? (bool looping) {
                                  unawaited(
                                    widget.controller.setLooping(looping),
                                  );
                                }
                              : null,
                        ),
                      ],
                    ),
                  ],
                ),
              ],
            ),
          ),
        );
      },
    );
  }

  void _togglePlayPause() {
    if (widget.controller.value.isPlaying) {
      unawaited(widget.controller.pause());
    } else {
      unawaited(widget.controller.play());
    }
  }

  void _toggleMute() {
    final double currentVolume = widget.controller.value.volume;
    if (currentVolume > 0) {
      _lastNonZeroVolume = currentVolume;
      unawaited(widget.controller.setVolume(0));
    } else {
      final double restored = _lastNonZeroVolume > 0 ? _lastNonZeroVolume : 1.0;
      unawaited(widget.controller.setVolume(restored));
    }
  }

  void _onVolumeChanged(double volume) {
    if (volume > 0) {
      _lastNonZeroVolume = volume;
    }
    unawaited(widget.controller.setVolume(volume));
  }

  IconData _volumeIcon(double volume) {
    if (volume <= 0) {
      return Icons.volume_off;
    }
    if (volume < 0.5) {
      return Icons.volume_down;
    }
    return Icons.volume_up;
  }
}

class _SeekBarSection extends StatelessWidget {
  const _SeekBarSection({
    required this.enabled,
    required this.durationMs,
    required this.positionMs,
    required this.displayPosition,
    required this.totalDuration,
    required this.buffered,
    required this.onChanged,
    required this.onChangeEnd,
  });

  final bool enabled;
  final double durationMs;
  final double positionMs;
  final Duration displayPosition;
  final Duration totalDuration;
  final List<DurationRange> buffered;
  final ValueChanged<double> onChanged;
  final ValueChanged<double> onChangeEnd;

  @override
  Widget build(BuildContext context) {
    final ColorScheme colors = Theme.of(context).colorScheme;
    final TextTheme textTheme = Theme.of(context).textTheme;

    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        Stack(
          alignment: Alignment.center,
          children: <Widget>[
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 24),
              child: CustomPaint(
                key: PlaybackControls.bufferedBarKey,
                size: const Size(double.infinity, 6),
                painter: _BufferedRangePainter(
                  duration: totalDuration,
                  buffered: buffered,
                  trackColor: colors.surfaceContainerHighest,
                  bufferedColor: colors.primary.withValues(alpha: 0.35),
                ),
              ),
            ),
            SliderTheme(
              data: SliderTheme.of(context).copyWith(
                trackHeight: 4,
                inactiveTrackColor: Colors.transparent,
              ),
              child: Slider(
                key: PlaybackControls.seekSliderKey,
                max: durationMs > 0 ? durationMs : 1.0,
                value: durationMs > 0 ? positionMs : 0.0,
                onChanged: enabled ? onChanged : null,
                onChangeEnd: enabled ? onChangeEnd : null,
              ),
            ),
          ],
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 12),
          child: Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            children: <Widget>[
              Text(
                _formatDuration(displayPosition),
                style: textTheme.labelMedium?.copyWith(
                  fontFeatures: const <FontFeature>[
                    FontFeature.tabularFigures(),
                  ],
                ),
              ),
              Text(
                _formatDuration(totalDuration),
                style: textTheme.labelMedium?.copyWith(
                  fontFeatures: const <FontFeature>[
                    FontFeature.tabularFigures(),
                  ],
                ),
              ),
            ],
          ),
        ),
      ],
    );
  }

  String _formatDuration(Duration duration) {
    final int totalSeconds = math.max(duration.inSeconds, 0);
    final int hours = totalSeconds ~/ 3600;
    final int minutes = (totalSeconds % 3600) ~/ 60;
    final int seconds = totalSeconds % 60;
    final String mm = minutes.toString().padLeft(2, '0');
    final String ss = seconds.toString().padLeft(2, '0');
    if (hours > 0) {
      return '$hours:$mm:$ss';
    }
    return '$mm:$ss';
  }
}

class _BufferedRangePainter extends CustomPainter {
  const _BufferedRangePainter({
    required this.duration,
    required this.buffered,
    required this.trackColor,
    required this.bufferedColor,
  });

  final Duration duration;
  final List<DurationRange> buffered;
  final Color trackColor;
  final Color bufferedColor;

  @override
  void paint(Canvas canvas, Size size) {
    final double radius = size.height / 2;
    final Paint trackPaint = Paint()..color = trackColor;
    canvas.drawRRect(
      RRect.fromRectAndRadius(Offset.zero & size, Radius.circular(radius)),
      trackPaint,
    );

    final int totalMs = duration.inMilliseconds;
    if (totalMs <= 0 || buffered.isEmpty) {
      return;
    }

    final Paint bufferedPaint = Paint()..color = bufferedColor;
    for (final DurationRange range in buffered) {
      final double startFraction = (range.start.inMilliseconds / totalMs).clamp(
        0.0,
        1.0,
      );
      final double endFraction = (range.end.inMilliseconds / totalMs).clamp(
        0.0,
        1.0,
      );
      if (endFraction <= startFraction) {
        continue;
      }
      final Rect rect = Rect.fromLTRB(
        startFraction * size.width,
        0,
        endFraction * size.width,
        size.height,
      );
      canvas.drawRRect(
        RRect.fromRectAndRadius(rect, Radius.circular(radius)),
        bufferedPaint,
      );
    }
  }

  @override
  bool shouldRepaint(_BufferedRangePainter oldDelegate) {
    return duration != oldDelegate.duration ||
        buffered != oldDelegate.buffered ||
        trackColor != oldDelegate.trackColor ||
        bufferedColor != oldDelegate.bufferedColor;
  }
}
