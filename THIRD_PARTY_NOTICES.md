# Third-Party Notices

`video_player_linux` (`Copyright 2026 Carlos Mendonça`) is licensed under the
**BSD 3-Clause License** (`SPDX-License-Identifier: BSD-3-Clause`, see
[`LICENSE`](LICENSE)).

This project is an independent personal open-source project and is not affiliated with, endorsed by, or sponsored by Google LLC, the Flutter team, or the GStreamer / FreeDesktop project. "Flutter" and the Flutter logo are trademarks of Google LLC.

---

## Direct & Transitive Dart / Flutter Dependencies

The following Dart and Flutter packages are declared as direct or example
dependencies of `video_player_linux` (fetched via pub or the Flutter SDK; none
of these packages are vendored into this repository):

| Package | Scope | Upstream Source | License |
| --- | --- | --- | --- |
| `flutter` (`flutter_test`) | Direct / Dev (Flutter SDK) | [`flutter/flutter`](https://github.com/flutter/flutter) | `BSD-3-Clause` ([upstream license](https://github.com/flutter/flutter/blob/master/LICENSE)) |
| `video_player_platform_interface` | Direct (`lib/`) | [`flutter/packages`](https://github.com/flutter/packages/tree/main/packages/video_player/video_player_platform_interface) | `BSD-3-Clause` ([upstream license](https://github.com/flutter/packages/blob/main/packages/video_player/video_player_platform_interface/LICENSE)) |
| `meta` | Direct (`lib/`) | [`dart-lang/sdk` (`pkg/meta`)](https://github.com/dart-lang/sdk/tree/main/pkg/meta) | `BSD-3-Clause` ([upstream license](https://github.com/dart-lang/sdk/blob/main/pkg/meta/LICENSE)) |
| `flutter_lints` | Dev | [`flutter/packages`](https://github.com/flutter/packages/tree/main/packages/flutter_lints) | `BSD-3-Clause` ([upstream license](https://github.com/flutter/packages/blob/main/packages/flutter_lints/LICENSE)) |
| `video_player` | Example (`example/`) | [`flutter/packages`](https://github.com/flutter/packages/tree/main/packages/video_player/video_player) | `BSD-3-Clause` ([upstream license](https://github.com/flutter/packages/blob/main/packages/video_player/video_player/LICENSE)) |
| `material_ui` | Example (`example/`) | [`material_ui` on pub.dev](https://pub.dev/packages/material_ui) | `BSD-3-Clause` ([package license](https://pub.dev/packages/material_ui/license)) |
| `integration_test` | Example Dev (Flutter SDK) | [`flutter/flutter`](https://github.com/flutter/flutter/tree/master/packages/integration_test) | `BSD-3-Clause` ([upstream license](https://github.com/flutter/flutter/blob/master/LICENSE)) |

Transitive Dart and Flutter packages resolved via `pubspec.lock` (such as
`plugin_platform_interface`, `lints`, `collection`, `matcher`, `path`, and
`vector_math`) are standard Dart/Flutter ecosystem packages licensed primarily
under `BSD-3-Clause`. Applications built with Flutter can inspect the complete
resolved dependency license set at runtime via Flutter's `LicenseRegistry` or at
build time via `flutter pub deps`.

---

## System Dynamic Runtime Libraries (Not Bundled)

`video_player_linux` **does not bundle, vendor, or statically link** GStreamer,
FFmpeg, GTK, or `libepoxy`. Instead, the native Linux plugin dynamically links
against the host operating system or sandbox runtime's shared libraries at build
and runtime, and GStreamer dynamically loads codec/demuxer plugins installed on
the user's system via `dlopen`.

| Component | Linkage / Loading | Source | License |
| --- | --- | --- | --- |
| **GStreamer Core** (`gstreamer-1.0`) | Dynamically linked system library | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` |
| **GStreamer Base Plugins** (`gst-plugins-base`: `gstreamer-video-1.0`, `gstreamer-app-1.0`, `gstreamer-pbutils-1.0`, optional `gstreamer-gl-1.0`) | Dynamically linked system library | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` |
| **GStreamer Good Plugins** (`gst-plugins-good`) | Dynamically loaded at runtime | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` |
| **GStreamer Bad Plugins** (`gst-plugins-bad`, optional host-installed) | Dynamically loaded from host/runtime | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` (individual plugins may carry additional licenses) |
| **GStreamer Ugly Plugins** (`gst-plugins-ugly`, optional host-installed) | Dynamically loaded from host/runtime | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` / `GPL-2.0-or-later` |
| **GStreamer FFmpeg/Libav Plugin** (`gst-libav`, optional host-installed) | Dynamically loaded from host/runtime | GStreamer / FFmpeg (`https://gstreamer.freedesktop.org`, `https://ffmpeg.org`) | `LGPL-2.1-or-later` or `GPL-2.0-or-later` / `GPL-3.0-or-later` (depending on FFmpeg build) |
| **GStreamer VA-API Plugin** (`gst-vaapi`, optional host-installed) | Dynamically loaded from host/runtime | GStreamer / FreeDesktop (`https://gstreamer.freedesktop.org`) | `LGPL-2.1-or-later` |
| **GTK 3** (`gtk+-3.0`, via Flutter Linux embedder) | Dynamically linked system library | The GTK Team (`https://www.gtk.org`) | `LGPL-2.1-or-later` |
| **`libepoxy`** (`epoxy`, optional when `HAVE_GSTREAMER_GL=1`) | Dynamically linked system library | Eric Anholt & libepoxy contributors (`https://github.com/anholt/libepoxy`) | `MIT` |

### Downstream Packaging & Redistribution Notice

Because `video_player_linux` only links dynamically against system libraries and
does not redistribute any GStreamer or FFmpeg binaries, the plugin itself is
distributed solely under `BSD-3-Clause`.

However, **downstream application packagers** who choose to bundle GStreamer
plugins, FFmpeg (`gst-libav`), or patent-encumbered codecs inside their own
application distributions (for example, via Flatpak extensions such as
`org.freedesktop.Platform.ffmpeg-full`, Snap `stage-packages`, or self-contained
bundles) are solely responsible for complying with the applicable `LGPL` / `GPL`
/ `MIT` license obligations (including copyright notices, corresponding source
offers, and relinking requirements) as well as any codec patent licensing
requirements in their target jurisdictions. See [`doc/packaging.md`](doc/packaging.md)
for packaging guidance.

---

## Bundled Test Media Provenance

| Asset | Provenance | License |
| --- | --- | --- |
| [`example/assets/sample.webm`](example/assets/sample.webm) | Original 2-second synthetic VP8 video + Opus audio test clip generated specifically for this repository's example app and headless integration tests. Contains no third-party copyrighted audiovisual content. | `BSD-3-Clause` (`Copyright 2026 Carlos Mendonça`, see [`LICENSE`](LICENSE)) |
