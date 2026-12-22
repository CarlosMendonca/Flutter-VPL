// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// Linux federated implementation of the `video_player` plugin backed by
/// GStreamer.
///
/// The `VideoPlayerLinux` platform implementation is added in Phase 2; this
/// entry point currently exposes the Linux diagnostic, renderer, and structured
/// error types defined by the Dart <-> Native protocol contract.
library;

export 'src/messages.dart'
    show
        VideoPlayerLinuxDiagnostics,
        VideoPlayerLinuxErrorCode,
        VideoPlayerLinuxErrorDetails,
        VideoPlayerLinuxRendererType;
