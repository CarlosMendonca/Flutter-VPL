// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

/// Linux federated implementation of the `video_player` plugin backed by
/// GStreamer.
///
/// Automatically registered with `VideoPlayerPlatform.instance` via
/// `VideoPlayerLinux.registerWith`. Also exposes Linux-specific diagnostics
/// (`VideoPlayerLinuxDiagnostics`, `VideoPlayerLinuxRendererType`,
/// `LinuxRendererFallbackEvent`) and structured error helpers
/// (`MissingCodecException`, `VideoPlayerLinuxErrorCode`,
/// `VideoPlayerLinuxErrorDetails`).
library;

export 'src/errors.dart'
    show
        MissingCodecException,
        isMissingCodecError,
        isRendererFallbackFailedError,
        tryParseLinuxErrorDetails;
export 'src/messages.dart'
    show
        LinuxRendererFallbackEvent,
        VideoPlayerLinuxDiagnostics,
        VideoPlayerLinuxErrorCode,
        VideoPlayerLinuxErrorDetails,
        VideoPlayerLinuxRendererType;
export 'src/video_player_linux.dart' show VideoPlayerLinux;
