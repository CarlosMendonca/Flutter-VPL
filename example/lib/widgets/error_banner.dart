// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:material_ui/material_ui.dart';
import 'package:video_player_linux/video_player_linux.dart';

import '../models/player_error.dart';

/// Hardened error banner displaying structured Linux video player errors,
/// missing GStreamer plugins, and distro install hints.
class PlayerErrorBanner extends StatelessWidget {
  /// Creates a [PlayerErrorBanner].
  const PlayerErrorBanner({required this.error, this.onRetry, super.key});

  /// The structured error to display.
  final PlayerErrorInfo error;

  /// Optional retry callback invoked when the user presses the Retry button.
  final VoidCallback? onRetry;

  @override
  Widget build(BuildContext context) {
    final ColorScheme colors = Theme.of(context).colorScheme;
    final TextTheme textTheme = Theme.of(context).textTheme;
    final VideoPlayerLinuxErrorDetails? details = error.details;
    final List<String> missingPlugins = error.missingPlugins;
    final List<String> suggestedPackages = error.suggestedPackages;
    final List<DistroInstallHint> hints = error.distroInstallHints;

    return Card(
      color: colors.errorContainer,
      margin: EdgeInsets.zero,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Row(
              children: <Widget>[
                Icon(
                  error.isMissingCodec
                      ? Icons.extension_off_outlined
                      : Icons.error_outline,
                  color: colors.onErrorContainer,
                ),
                const SizedBox(width: 8),
                Expanded(
                  child: Text(
                    error.isMissingCodec
                        ? 'Missing GStreamer Codec'
                        : 'Playback Error',
                    style: textTheme.titleMedium?.copyWith(
                      color: colors.onErrorContainer,
                      fontWeight: FontWeight.bold,
                    ),
                  ),
                ),
                Chip(
                  label: Text(
                    error.code,
                    style: textTheme.labelSmall?.copyWith(
                      color: colors.onError,
                    ),
                  ),
                  backgroundColor: colors.error,
                  side: BorderSide.none,
                  visualDensity: VisualDensity.compact,
                ),
              ],
            ),
            const SizedBox(height: 8),
            SelectableText(
              error.message,
              style: textTheme.bodyMedium?.copyWith(
                color: colors.onErrorContainer,
              ),
            ),
            if (missingPlugins.isNotEmpty) ...<Widget>[
              const SizedBox(height: 12),
              Text(
                'Missing GStreamer plugins:',
                style: textTheme.labelLarge?.copyWith(
                  color: colors.onErrorContainer,
                  fontWeight: FontWeight.w600,
                ),
              ),
              const SizedBox(height: 4),
              for (final String plugin in missingPlugins)
                Padding(
                  padding: const EdgeInsets.only(left: 8, top: 2),
                  child: Text(
                    '• $plugin',
                    style: textTheme.bodySmall?.copyWith(
                      color: colors.onErrorContainer,
                    ),
                  ),
                ),
            ],
            if (suggestedPackages.isNotEmpty) ...<Widget>[
              const SizedBox(height: 12),
              Text(
                'Suggested packages:',
                style: textTheme.labelLarge?.copyWith(
                  color: colors.onErrorContainer,
                  fontWeight: FontWeight.w600,
                ),
              ),
              const SizedBox(height: 4),
              Wrap(
                spacing: 6,
                runSpacing: 6,
                children: <Widget>[
                  for (final String pkg in suggestedPackages)
                    Chip(
                      label: Text(pkg),
                      visualDensity: VisualDensity.compact,
                    ),
                ],
              ),
            ],
            if (hints.isNotEmpty) ...<Widget>[
              const SizedBox(height: 12),
              Text(
                'Distro install hints:',
                style: textTheme.labelLarge?.copyWith(
                  color: colors.onErrorContainer,
                  fontWeight: FontWeight.w600,
                ),
              ),
              const SizedBox(height: 6),
              for (final DistroInstallHint hint in hints)
                Padding(
                  padding: const EdgeInsets.only(bottom: 6),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: <Widget>[
                      Text(
                        hint.distro,
                        style: textTheme.labelMedium?.copyWith(
                          color: colors.onErrorContainer,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                      const SizedBox(height: 2),
                      Container(
                        width: double.infinity,
                        padding: const EdgeInsets.symmetric(
                          horizontal: 10,
                          vertical: 6,
                        ),
                        decoration: BoxDecoration(
                          color: colors.surface.withValues(alpha: 0.7),
                          borderRadius: BorderRadius.circular(6),
                        ),
                        child: SelectableText(
                          hint.command,
                          style: textTheme.bodySmall?.copyWith(
                            fontFamily: 'monospace',
                            color: colors.onSurface,
                          ),
                        ),
                      ),
                    ],
                  ),
                ),
            ],
            if (details != null &&
                (details.gstreamerDomain != null ||
                    details.debugInfo != null)) ...<Widget>[
              const SizedBox(height: 8),
              Text(
                'GStreamer details: '
                '${details.gstreamerDomain ?? 'unknown'} '
                '(code ${details.gstreamerCode ?? -1})'
                '${details.debugInfo != null ? ' — ${details.debugInfo}' : ''}',
                style: textTheme.bodySmall?.copyWith(
                  color: colors.onErrorContainer.withValues(alpha: 0.85),
                ),
              ),
            ],
            if (onRetry != null) ...<Widget>[
              const SizedBox(height: 12),
              Align(
                alignment: Alignment.centerRight,
                child: FilledButton.tonalIcon(
                  onPressed: onRetry,
                  icon: const Icon(Icons.refresh),
                  label: const Text('Retry'),
                ),
              ),
            ],
          ],
        ),
      ),
    );
  }
}
