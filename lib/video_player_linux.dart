// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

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
