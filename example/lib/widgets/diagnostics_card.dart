// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:material_ui/material_ui.dart';
import 'package:video_player_linux/video_player_linux.dart';

/// Displays Linux renderer tier, fallback reason, GStreamer version, codec,
/// and hardware acceleration diagnostics for the active player.
class DiagnosticsCard extends StatelessWidget {
  /// Creates a [DiagnosticsCard].
  const DiagnosticsCard({
    required this.diagnostics,
    this.isLoading = false,
    this.onRefresh,
    super.key,
  });

  /// Key for the refresh diagnostics button.
  static const Key refreshKey = Key('diagnostics-refresh-button');

  /// Latest fetched diagnostics snapshot, or `null` when unavailable.
  final VideoPlayerLinuxDiagnostics? diagnostics;

  /// Whether a diagnostics fetch is currently in progress.
  final bool isLoading;

  /// Optional callback invoked when the user presses refresh.
  final VoidCallback? onRefresh;

  @override
  Widget build(BuildContext context) {
    final ColorScheme colors = Theme.of(context).colorScheme;
    final TextTheme textTheme = Theme.of(context).textTheme;
    final VideoPlayerLinuxDiagnostics? data = diagnostics;

    return Card(
      margin: EdgeInsets.zero,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Row(
              children: <Widget>[
                Icon(Icons.monitor_heart_outlined, color: colors.primary),
                const SizedBox(width: 8),
                Expanded(
                  child: Text(
                    'Linux Renderer & GStreamer Diagnostics',
                    style: textTheme.titleMedium?.copyWith(
                      fontWeight: FontWeight.w600,
                    ),
                  ),
                ),
                IconButton(
                  key: refreshKey,
                  tooltip: 'Refresh diagnostics',
                  onPressed: isLoading ? null : onRefresh,
                  icon: isLoading
                      ? const SizedBox(
                          width: 18,
                          height: 18,
                          child: CircularProgressIndicator(strokeWidth: 2),
                        )
                      : const Icon(Icons.refresh),
                ),
              ],
            ),
            const SizedBox(height: 12),
            if (data == null)
              Text(
                'Diagnostics unavailable (player not initialized or native '
                'Linux plugin channel not attached).',
                style: textTheme.bodyMedium?.copyWith(
                  color: colors.onSurfaceVariant,
                ),
              )
            else ...<Widget>[
              Wrap(
                spacing: 16,
                runSpacing: 12,
                children: <Widget>[
                  _DiagnosticItem(
                    label: 'Renderer Tier',
                    value: _formatRenderer(data.rendererType),
                  ),
                  _DiagnosticItem(
                    label: 'Acceleration',
                    value: data.hardwareAccelerated ? 'Hardware' : 'Software',
                  ),
                  _DiagnosticItem(
                    label: 'GStreamer Version',
                    value: data.gstreamerVersion ?? 'Unknown',
                  ),
                  _DiagnosticItem(
                    label: 'Video Codec',
                    value: data.videoCodec ?? 'Unknown',
                  ),
                  _DiagnosticItem(
                    label: 'Audio Codec',
                    value: data.audioCodec ?? 'None / Unknown',
                  ),
                  _DiagnosticItem(
                    label: 'Stream Mode',
                    value: data.isLive ? 'Live' : 'On-demand',
                  ),
                  _DiagnosticItem(
                    label: 'IDs',
                    value: 'player=${data.playerId}, texture=${data.textureId}',
                  ),
                ],
              ),
              if (data.fallbackReason != null &&
                  data.fallbackReason!.isNotEmpty) ...<Widget>[
                const SizedBox(height: 12),
                Container(
                  width: double.infinity,
                  padding: const EdgeInsets.all(10),
                  decoration: BoxDecoration(
                    color: colors.tertiaryContainer,
                    borderRadius: BorderRadius.circular(8),
                  ),
                  child: Row(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: <Widget>[
                      Icon(
                        Icons.info_outline,
                        size: 18,
                        color: colors.onTertiaryContainer,
                      ),
                      const SizedBox(width: 8),
                      Expanded(
                        child: Text(
                          'Fallback reason: ${data.fallbackReason}',
                          style: textTheme.bodySmall?.copyWith(
                            color: colors.onTertiaryContainer,
                          ),
                        ),
                      ),
                    ],
                  ),
                ),
              ],
            ],
          ],
        ),
      ),
    );
  }

  String _formatRenderer(VideoPlayerLinuxRendererType renderer) {
    return switch (renderer) {
      VideoPlayerLinuxRendererType.glTexture => 'gl_texture (OpenGL Texture)',
      VideoPlayerLinuxRendererType.pixelBuffer =>
        'pixel_buffer (Software Pixel Buffer)',
      VideoPlayerLinuxRendererType.unknown => 'unknown',
    };
  }
}

class _DiagnosticItem extends StatelessWidget {
  const _DiagnosticItem({required this.label, required this.value});

  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    final TextTheme textTheme = Theme.of(context).textTheme;
    final ColorScheme colors = Theme.of(context).colorScheme;

    return ConstrainedBox(
      constraints: const BoxConstraints(minWidth: 160),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          Text(
            label,
            style: textTheme.labelSmall?.copyWith(
              color: colors.onSurfaceVariant,
            ),
          ),
          const SizedBox(height: 2),
          Text(
            value,
            style: textTheme.bodyMedium?.copyWith(fontWeight: FontWeight.w500),
          ),
        ],
      ),
    );
  }
}
