# video_player_linux

[![CI](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/ci.yml/badge.svg)](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/ci.yml)
[![Distro Matrix](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/distro-matrix.yml/badge.svg)](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/distro-matrix.yml)
[![CodeQL](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/codeql.yml/badge.svg)](https://github.com/CarlosMendonca/Flutter-VPL/actions/workflows/codeql.yml)
[![pub package](https://img.shields.io/pub/v/video_player_linux.svg)](https://pub.dev/packages/video_player_linux)
[![pub points](https://img.shields.io/pub/points/video_player_linux)](https://pub.dev/packages/video_player_linux/score)
[![license](https://img.shields.io/badge/license-BSD--3--Clause-blue.svg)](https://github.com/CarlosMendonca/Flutter-VPL/blob/main/LICENSE)
[![platform](https://img.shields.io/badge/platform-Linux-FCC624?logo=linux&logoColor=black)](https://docs.flutter.dev/platform-integration/linux/building)

A lightweight, zero-config Linux implementation of [`package:video_player`](https://pub.dev/packages/video_player) backed by the system **GStreamer** multimedia stack, featuring zero-copy OpenGL textures (`FlTextureGL`) with automatic software pixel-buffer fallback (`FlPixelBufferTexture`).

> [!NOTE]
> **Experimental Project:** This is a personal, experimental open-source project built and maintained on a **best-effort basis** with the help of **Gemini models**, and comes with **no guarantees or warranties**. Pull requests and contributions may be accepted on a best-effort basis; maintenance, PR reviews, testing, and issue triage are automated with the help of Gemini models. See [`CONTRIBUTING.md`](CONTRIBUTING.md) for details.

---

## What This Project IS — and IS NOT

### What it IS
- **A federated Linux implementation of `package:video_player`**: Plugs directly into Flutter's standard `VideoPlayerPlatform` interface (`video_player_platform_interface`) so you write standard `VideoPlayerController` and `VideoPlayer` widget code with zero `main()` initialization boilerplate.
- **System-native and lightweight**: Dynamically links against the host or sandbox runtime's GStreamer stack—analogous to [`video_player_win`](https://pub.dev/packages/video_player_win) for Windows Media Foundation—keeping your application binary small and letting the OS or Flatpak/Snap runtime deliver security updates and hardware video codecs.
- **Resilient and hardened**: Implements tiered GPU-to-CPU rendering fallback, automatic hardware-to-software decoder retry on preroll failure, headless audio `fakesink` fallback, strict URI/asset/header sanitization, bounded frame buffers, and structured `missing_codec` diagnostics.

### What it is NOT
- **Not a bundled FFmpeg or `libmpv` distribution**: This plugin does not ship private copies of FFmpeg, `libmpv`, or proprietary codecs inside your app binary.
- **Not a standalone custom player API**: It does not replace `package:video_player` with a new controller or widget hierarchy; only optional Linux diagnostics and structured error helpers are exported from `package:video_player_linux`.
- **Not a guarantee of patent-encumbered codecs on bare distros**: Codecs such as H.264, HEVC, and AAC depend on GStreamer plugins installed by the distribution or app runtime (such as `gst-plugins-ugly`, `gst-libav`, or Flatpak's `org.freedesktop.Platform.ffmpeg-full`). When a required codec is absent, `video_player_linux` reports a structured `missing_codec` `PlatformException` with missing plugin names and distro package hints rather than failing silently.

---

## How to Use It

### 1. Add dependencies (Zero-Config Federated Usage)

Add `video_player` and `video_player_linux` to your app's `pubspec.yaml`:

```yaml
dependencies:
  flutter:
    sdk: flutter
  video_player: ^2.9.0
  video_player_linux: ^0.1.0
```

> **Zero initialization boilerplate:** `video_player_linux` declares `dartPluginClass: VideoPlayerLinux` and `implements: video_player`. Flutter's generated plugin registrant automatically registers it on Linux before `main()` runs—no manual `registerWith()` call is required. Because this is an independent community federated plugin, declare both `video_player` and `video_player_linux` in `pubspec.yaml`.

### 2. Play video with standard `VideoPlayerController`

```dart
import 'package:flutter/material.dart';
import 'package:video_player/video_player.dart';

class LinuxVideoPlayerDemo extends StatefulWidget {
  const LinuxVideoPlayerDemo({super.key});

  @override
  State<LinuxVideoPlayerDemo> createState() => _LinuxVideoPlayerDemoState();
}

class _LinuxVideoPlayerDemoState extends State<LinuxVideoPlayerDemo> {
  late final VideoPlayerController _controller;

  @override
  void initState() {
    super.initState();
    _controller = VideoPlayerController.networkUrl(
      Uri.parse(
        'https://flutter.github.io/assets-for-api-docs/assets/videos/bee.mp4',
      ),
    )..initialize().then((_) {
        if (mounted) {
          setState(() {});
          _controller.play();
        }
      });
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    if (!_controller.value.isInitialized) {
      return const Center(child: CircularProgressIndicator());
    }
    return AspectRatio(
      aspectRatio: _controller.value.aspectRatio,
      child: VideoPlayer(_controller),
    );
  }
}
```

### 3. Optional: Structured `missing_codec` handling & diagnostics

You can optionally import `package:video_player_linux/video_player_linux.dart` to inspect structured error details (for example, showing distro-specific install instructions when a codec plugin is missing) or query runtime renderer diagnostics:

```dart
import 'package:flutter/services.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_linux/video_player_linux.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

Future<void> initializeWithDiagnostics(VideoPlayerController controller) async {
  try {
    await controller.initialize();
  } on PlatformException catch (e) {
    final MissingCodecException? missingCodec =
        MissingCodecException.tryParse(e);
    if (missingCodec != null) {
      debugPrint('Missing GStreamer plugins: ${missingCodec.missingPlugins}');
      debugPrint('Suggested packages: ${missingCodec.suggestedPackages}');
      debugPrint(missingCodec.installHint);
    }
    rethrow;
  }

  // Optional: inspect active renderer tier (gl_texture vs pixel_buffer),
  // fallback reason, codecs, and hardware acceleration status on Linux.
  final VideoPlayerPlatform platform = VideoPlayerPlatform.instance;
  if (platform is VideoPlayerLinux) {
    final VideoPlayerLinuxDiagnostics diagnostics =
        await platform.getDiagnostics(controller.playerId);
    debugPrint(
      'Renderer: ${diagnostics.rendererType.wireValue} '
      '(hwAccel=${diagnostics.hardwareAccelerated}, '
      'fallback=${diagnostics.fallbackReason})',
    );
  }
}
```

---

## Support Policy & CI Matrix

`video_player_linux` follows a **latest-only Linux support policy**: it targets the **latest stable and rolling Linux distributions** (`ubuntu-latest`, `debian:stable`, `fedora:latest`, `archlinux:latest`, and rolling Nix `flake.nix` / `devenv.nix`). Backward compatibility with older or legacy LTS distributions is **not guaranteed or CI-tested** and is left as an exercise to the user or packager.

| Tier | Targets | Verification Scope | Cadence / Workflow |
| --- | --- | --- | --- |
| **CI-verified (Primary)** | `ubuntu-latest` | Dart format/analyze/tests, `pana` & `pub publish --dry-run`, C++17 native unit tests (ASan + UBSan + LSan), Flutter Linux build & headless `xvfb-run` integration tests (`auto` & `software` renderers), CodeQL (`cpp` & `actions`) | Every push & PR ([`ci.yml`](.github/workflows/ci.yml), [`codeql.yml`](.github/workflows/codeql.yml)) |
| **CI-verified (Distro Matrix)** | `debian:stable-slim`, `archlinux:latest` | Documented dependency installation, `pkg-config` & `gst-inspect-1.0` verification, C++17 native unit tests (ASan + UBSan) | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](.github/workflows/distro-matrix.yml)) |
| **CI-verified (Distro Matrix + E2E)** | `fedora:latest` | Documented dependency installation, `pkg-config` & `gst-inspect-1.0` verification, C++17 native unit tests (ASan + UBSan), full Flutter Linux build & headless `xvfb-run` integration tests (`auto` & `software` renderers) | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](.github/workflows/distro-matrix.yml)) |
| **CI-verified (Nix Eval)** | Nix (`flake.nix` + `devenv.nix`) | Derivation & environment evaluation for both `x86_64-linux` and `aarch64-linux` | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](.github/workflows/distro-matrix.yml)) |
| **Community-tested / Best-effort** | Gentoo Linux, ARM64 (`aarch64-linux`) runtime, Flatpak / Snap runtimes, older / legacy LTS distros | Packaging guidance & best-effort community reports (older LTS compatibility is left to the user or packager) | Community / best-effort ([`doc/packaging.md`](doc/packaging.md)) |

---

## System Dependencies (Build & Runtime)

`video_player_linux` separates **required core GStreamer libraries** from **optional OpenGL zero-copy headers** (`gstreamer-gl-1.0`) and **runtime codec plugin sets**. If `gstreamer-gl-1.0` is unavailable at build time, CMake logs a clear warning and compiles cleanly using the `FlPixelBufferTexture` software fallback (`HAVE_GSTREAMER_GL=0`).

### Ubuntu / Debian

```bash
# Required build headers (includes core GStreamer + base plugins + gstreamer-gl)
sudo apt-get install -y \
  libgstreamer1.0-dev \
  libgstreamer-plugins-base1.0-dev \
  pkg-config

# Recommended runtime plugins:
# - base & good: core containers (WebM, Matroska, MP4/ISO, Ogg), VP8/VP9, HTTP/TLS
# - gl: zero-copy OpenGL texture acceleration (optional; falls back to CPU if absent)
# - bad, ugly, libav: H.264, HEVC, AAC, HLS/DASH adaptive streaming
# - vaapi: Intel/AMD VA-API hardware video decoding (optional)
sudo apt-get install -y \
  gstreamer1.0-plugins-base \
  gstreamer1.0-plugins-good \
  gstreamer1.0-gl \
  gstreamer1.0-plugins-bad \
  gstreamer1.0-plugins-ugly \
  gstreamer1.0-libav \
  gstreamer1.0-vaapi
```

### Fedora

```bash
# Required build headers (includes core GStreamer + base plugins + gstreamer-gl)
sudo dnf install -y \
  gstreamer1-devel \
  gstreamer1-plugins-base-devel \
  pkgconf-pkg-config

# Recommended runtime plugins (base/good/bad-free + VA-API)
sudo dnf install -y \
  gstreamer1-plugins-base \
  gstreamer1-plugins-good \
  gstreamer1-plugins-bad-free \
  gstreamer1-vaapi

# Optional patent-encumbered codecs (H.264/HEVC/AAC via RPM Fusion Free):
sudo dnf install -y \
  gstreamer1-plugins-ugly \
  gstreamer1-libav
```

### Arch Linux

```bash
# Core GStreamer + base plugins (includes headers & gstreamer-gl)
sudo pacman -S --needed \
  gstreamer \
  gst-plugins-base \
  gst-plugins-base-libs \
  pkgconf

# Recommended runtime codecs & hardware decoding
sudo pacman -S --needed \
  gst-plugins-good \
  gst-plugins-bad \
  gst-plugins-ugly \
  gst-libav \
  gst-plugin-va
```

### Gentoo Linux

```bash
# Required build headers & core runtime libraries
sudo emerge --ask --noreplace \
  dev-build/cmake \
  dev-build/ninja \
  dev-util/pkgconf \
  x11-libs/gtk+:3 \
  media-libs/libepoxy \
  media-libs/gstreamer \
  media-libs/gst-plugins-base

# Recommended runtime plugins (containers, HTTP/HTTPS, codecs, VA-API)
sudo emerge --ask --noreplace \
  media-libs/gst-plugins-good \
  media-libs/gst-plugins-bad \
  media-libs/gst-plugins-ugly \
  media-plugins/gst-plugins-libav \
  media-plugins/gst-plugins-vaapi \
  media-plugins/gst-plugins-soup
```

> Enable the `opengl` (plus `egl`, `wayland`, and/or `X`) USE flags on `media-libs/gst-plugins-base` for Tier 1 zero-copy `FlTextureGL` acceleration. If built with `-opengl`, CMake automatically falls back to `HAVE_GSTREAMER_GL=0` (`FlPixelBufferTexture`). See [Gentoo packaging details](doc/packaging.md#7-gentoo-linux-first-class).

### NixOS

This repository provides first-class NixOS development shells both **without `devenv`** and **with `devenv`**:

```bash
# Without devenv (uses flake.nix with pkgs.mkShell and exports GST_PLUGIN_SYSTEM_PATH_1_0)
nix develop

# With devenv (uses devenv.nix + devenv.yaml with explicit PKG_CONFIG_PATH,
# GST_PLUGIN_SYSTEM_PATH_1_0, and LD_LIBRARY_PATH)
devenv shell
```

See [`flake.nix`](flake.nix), [`devenv.nix`](devenv.nix), and [NixOS packaging & `buildFlutterApplication` details](doc/packaging.md#6-nixos-first-class). On GStreamer 1.28+, VA-API hardware decoding is provided by the `gst-va` plugin inside `gst_all_1.gst-plugins-bad` (`gst_all_1.gst-vaapi` was removed in GStreamer 1.28).

---

## Distribution & Packaging Guide

Desktop Linux distributions vary significantly in what multimedia libraries they preinstall. In particular, **KDE Plasma 6**, minimal Arch/Debian installs, and containerized environments often do **not** ship GStreamer or its codec plugins out of the box. Always declare your multimedia runtime explicitly when distributing your app.

| Target Format | Recommended Strategy |
| --- | --- |
| **Flatpak** (Recommended) | Target `org.gnome.Platform` (bundles GStreamer base/good/bad + GL) and declare the `org.freedesktop.Platform.ffmpeg-full` extension for consistent H.264/HEVC/AAC playback across every distro. |
| **Snap** | Use the `gnome` extension (`extensions: [gnome]`), which bundles GTK 3 and the GStreamer runtime stack. |
| **`.deb` / `.rpm`** | Explicitly declare `gstreamer1.0-plugins-base`, `gstreamer1.0-plugins-good`, and `gstreamer1.0-gl` in `Depends:` / `Requires:` (and `gstreamer1.0-libav` / `gstreamer1.0-plugins-bad` / `gstreamer1.0-vaapi` in `Recommends:`). Never assume GStreamer is preinstalled on KDE Plasma 6 or minimal spins. |
| **NixOS** | Use `pkgs.flutter.buildFlutterApplication` with `wrapGAppsHook3` and `gst_all_1.*` in `buildInputs` so `GST_PLUGIN_SYSTEM_PATH_1_0` is wrapped automatically; use [`flake.nix`](flake.nix) (`nix develop`) or [`devenv.nix`](devenv.nix) (`devenv shell`) for development. |
| **Gentoo** | Declare `media-libs/gstreamer:1.0`, `media-libs/gst-plugins-{base,good,bad,ugly}`, and `media-plugins/gst-plugins-{libav,vaapi,soup}` in `DEPEND`/`RDEPEND` with `opengl`, `egl`, `wayland`/`X`, and `vaapi` USE flags. |

- **AppImage is intentionally not implemented:** Self-contained AppImages require either brittle host-GStreamer linking or bundling GStreamer, `gst-plugin-scanner`, and FFmpeg with a custom `AppRun` wrapper while excluding host GPU drivers. Use **Flatpak** (recommended) or [`video_player_media_kit`](https://pub.dev/packages/video_player_media_kit) when you specifically need a self-contained AppImage—see [AppImage caveats in `doc/packaging.md`](doc/packaging.md#8-appimage-not-implemented--what-it-would-take--caveats).

See [doc/packaging.md](doc/packaging.md) for complete copy-pasteable Flatpak manifests, `snapcraft.yaml`, `debian/control`, RPM `.spec`, `PKGBUILD`, NixOS (`flake.nix`, `devenv.nix`, `buildFlutterApplication`), Gentoo ebuild examples, and AppImage caveats.

---

## Environment Overrides & Troubleshooting

### Renderer override (`VIDEO_PLAYER_LINUX_RENDERER`)

Control the rendering backend at runtime via `VIDEO_PLAYER_LINUX_RENDERER`:

| Value | Behavior |
| --- | --- |
| `auto` *(default)* | Probes Flutter's raster-thread OpenGL/EGL context (`FlTextureGL`), upgrading to Tier 1 zero-copy `memory:GLMemory` on real hardware GPUs and automatically falling back to Tier 2 software pixel buffers (`FlPixelBufferTexture`) on software GL renderers (`llvmpipe`, `softpipe`, `swrast`, `lavapipe`, `swiftshader`) or if EGL wrapping/sink initialization fails. |
| `gl` | Requests OpenGL texture rendering (`FlTextureGL`), still automatically falling back cleanly to Tier 2 `FlPixelBufferTexture` on software GL renderers, missing EGL contexts, or when GL support is disabled at compile time (`HAVE_GSTREAMER_GL=0`) so an unshared texture ID is never exposed. |
| `software` | Forces Tier 2 CPU RGBA `FlPixelBufferTexture` rendering immediately. Ideal for headless CI (`xvfb-run`), virtual machines, or isolating GPU driver bugs. |

```bash
# Force software pixel-buffer rendering
VIDEO_PLAYER_LINUX_RENDERER=software ./my_flutter_app
```

### Troubleshooting commands

```bash
# Enable GStreamer warning/error logging
GST_DEBUG=2 ./my_flutter_app

# Verbose pipeline & decoder negotiation diagnostics
GST_DEBUG=playbin3:4,uridecodebin3:4,glimagesink:4 ./my_flutter_app

# Verify VA-API hardware video decoding capabilities on Intel/AMD GPUs
vainfo

# Inspect installed GStreamer plugins and verify specific decoders/elements
gst-inspect-1.0 playbin3
gst-inspect-1.0 glupload
gst-inspect-1.0 glcolorconvert
gst-inspect-1.0 avdec_h264
```

---

## Alternatives & When to Use Each

| Package | Backend | Binary Size Impact | Codec Availability | API Model | Hardware Decode | Best For |
| --- | --- | --- | --- | --- | --- | --- |
| **`video_player_linux`** *(this package)* | System **GStreamer** | **Tiny** (links system libs) | Host OS / Flatpak / Snap GStreamer plugins | Standard `package:video_player` federated plugin | VA-API, NVDEC, V4L2 (with auto SW retry) | Standard Flutter desktop apps, Flatpak/Snap apps, small footprint, native Linux integration |
| [`video_player_media_kit`](https://pub.dev/packages/video_player_media_kit) / [`media_kit`](https://pub.dev/packages/media_kit) | **`libmpv`** (FFmpeg) | **Large** (bundles/links `libmpv` + FFmpeg) | Broadest built-in format/codec support (SSA/ASS subtitles, obscure containers) | Both `video_player` adapter & rich custom `media_kit` API | VA-API, NVDEC, Vulkan, VDPAU | Media-centric apps needing advanced subtitles, playlists, filters, or bundled codecs everywhere |
| [`fvp`](https://pub.dev/packages/fvp) | **`libmdk`** (FFmpeg) | **Medium–Large** (prebuilt `libmdk` binaries) | Broad built-in codec support via FFmpeg | Registers as `video_player` backend + extra options | VA-API, CUDA/NVDEC, VDPAU | Apps wanting drop-in `video_player` with prebuilt multi-platform FFmpeg decoders |
| [`flutterpi_gstreamer_player`](https://pub.dev/packages/flutterpi_gstreamer_player) | **GStreamer** (`flutter-pi`) | **Tiny** | Embedded Linux GStreamer plugins | Custom / `flutter-pi` embedder integration | V4L2 / Raspberry Pi KMS/DRM | Headless/embedded Raspberry Pi kiosks running `flutter-pi` (not GTK desktop) |

### Decision Guide
- **Choose `video_player_linux`** when you want standard `package:video_player` compatibility on desktop Linux with minimal binary overhead, zero configuration, native GStreamer integration, and distro/Flatpak-managed codecs and security patches.
- **Choose `media_kit` / `video_player_media_kit`** when building a dedicated media player requiring rich subtitle styling, audio filters, frame-accurate seeking on obscure formats, or guaranteed codec availability on bare distros without Flatpak/Snap.
- **Choose `fvp`** when you want a prebuilt FFmpeg-backed `video_player` implementation across desktop platforms and are comfortable shipping prebuilt `libmdk` binaries.
- **Choose `flutterpi_gstreamer_player`** when targeting embedded Linux devices with `flutter-pi` instead of Flutter's GTK desktop embedder.

---

## Complementary Packages on Other Platforms

Flutter's [`video_player`](https://pub.dev/packages/video_player) uses a **federated plugin architecture**: your app depends on the platform-agnostic `package:video_player` API, while each operating system delegates to its native multimedia backend.

| Platform | Package | Native Multimedia Backend | Status |
| --- | --- | --- | --- |
| **Android** | [`video_player_android`](https://pub.dev/packages/video_player_android) | AndroidX Media3 / ExoPlayer | Official (`flutter/packages`) |
| **iOS & macOS** | [`video_player_avfoundation`](https://pub.dev/packages/video_player_avfoundation) | Apple AVFoundation | Official (`flutter/packages`) |
| **Web** | [`video_player_web`](https://pub.dev/packages/video_player_web) | HTML5 `<video>` | Official (`flutter/packages`) |
| **Windows** | [`video_player_win`](https://pub.dev/packages/video_player_win) | Windows Media Foundation | Community |
| **Linux** | **`video_player_linux`** *(this package)* | **GStreamer** | Community (Personal OSS) |

By combining `video_player` with `video_player_linux` (and `video_player_win` if targeting Windows), a single `VideoPlayerController` codebase runs natively across Android, iOS, macOS, Web, Windows, and Linux—each backed by that OS's native media stack.

---

## Fallback Architecture & Hardening

`video_player_linux` is engineered to degrade gracefully across heterogeneous Linux GPUs, display servers (Wayland/EGL and X11/GLX), headless CI runners, and varying distro codec installations.

```text
+-----------------------------------------------------------------------------+
|  Flutter App (package:video_player -> VideoPlayerLinux Dart Platform)       |
|  * Strict input validation (URI allowlist, asset path check, CRLF guard)    |
+--------------------------------------+--------------------------------------+
                                       | MethodChannel + FIFO EventChannel
                                       v
+-----------------------------------------------------------------------------+
|  Native Linux Plugin (GStreamer playbin3 -> playbin fallback)               |
|  * GLib main-thread marshaling (g_idle_add) + EventQueue (no listen race)   |
+-------------------+-------------------------+-------------------------------+
                    |                         |
       +------------+------------+            +--------------+----------------+
       | Video Rendering Tiers   |            | Decode / Audio / Codec Guards |
       v                         |            v                               |
+------+----------------------+  |   +--------+----------------------------+  |
| Tier 1: FlTextureGL         |  |   | HW Decode Preroll Failure?          |  |
| Zero-copy GstGLContext      |  |   | -> 1x auto retry skipping HW decode |  |
| (Flutter raster-thread EGL) |  |   |    (autoplug-select: va*/nv*/v4l2*) |  |
+------+----------------------+  |   +--------+----------------------------+  |
       | SW GL / EGL fails       |            |                               |
       | or RENDERER=software    |   +--------+----------------------------+  |
       | or HAVE_GSTREAMER_GL=0  |   | Audio Sink Unavailable (headless)?  |  |
       v                         |   | -> Silent playback via fakesink     |  |
+------+----------------------+  |   +--------+----------------------------+  |
| Tier 2: FlPixelBufferTexture|  |            |                               |
| Bounded triple-buffered     |  |   +--------+----------------------------+  |
| RGBA FrameBuffer (appsink)  |  |   | Missing Demuxer / Decoder Plugin?   |  |
+-----------------------------+  |   | -> Structured missing_codec error   |  |
                                 |   |    (missingPlugins + pkg hints)     |  |
                                 +---+-------------------------------------+--+
```

### 1. Tiered Rendering Fallback
- **Tier 1 (`gl_texture`)**: Uses `FlTextureGL` by lazily probing Flutter's actual raster-thread `EGLDisplay`/`EGLContext` (avoiding GTK/GDK cross-context sharing completely) and wrapping it into `GstGLContext` on hardware GPUs, with `GstGLSyncMeta` synchronization and defensive `glIsTexture()` validation for zero-copy GPU texture presentation.
- **Tier 2 (`pixel_buffer`)**: Automatically activates when software GL renderers (`llvmpipe`, `softpipe`, `swrast`, `lavapipe`, `swiftshader`) or Mesa software overrides are detected, when EGL wrapping or `glIsTexture()` validation fails at runtime, when `VIDEO_PLAYER_LINUX_RENDERER=software` is set, or when `gstreamer-gl-1.0` was unavailable at compile time (`HAVE_GSTREAMER_GL=0`). The plugin routes frames through `FlPixelBufferTexture` fed by an RGBA `appsink` and emits a non-fatal `rendererFallback` diagnostic event.

### 2. Hardware-Decoder Preroll Retry -> Software Decoding Fallback
Broken or outdated VA-API, NVDEC, or V4L2 drivers can fail during pipeline preroll. When a hardware decoder triggers a preroll decode error, `FallbackPolicy` performs a single automatic retry that skips hardware decoders (`va*`, `vaapi*`, `nv*`, `v4l2*`, and `Hardware`-klass factories) per player via GStreamer's `autoplug-select` signal so playback recovers cleanly using software decoding without mutating global plugin ranks.

### 3. Audio-less / Headless `fakesink` Fallback
On headless servers, CI runners (`xvfb-run`), Docker containers, or systems without an active PipeWire/PulseAudio/ALSA audio daemon, video playback should not fail just because an audio device cannot be opened. When audio sink initialization fails, the player automatically routes audio to `fakesink` so video continues smoothly.

### 4. Structured `missing_codec` `PlatformException` Diagnostics
GStreamer `missing-plugin` bus messages are intercepted via `gstpbutils` and mapped to `PlatformException(code: 'missing_codec', message: ..., details: ...)` with:
- `missingPlugins`: human-readable descriptions of missing demuxers/decoders
- `suggestedPackages`: distro-tailored install hints (`apt`, `dnf`, `pacman`, `emerge`, `nix`, and Flatpak `org.freedesktop.Platform.ffmpeg-full`)

### 5. Code & Security Hardening
- **Strict Dart analyzer lints**: `strict-casts`, `strict-inference`, `strict-raw-types`, and `flutter_lints` with strict custom rules (`--fatal-infos --fatal-warnings`).
- **Defense-in-depth input validation (Dart + C++)**: Strict URI scheme allowlist (`http`, `https`, `file`, `rtsp`, `rtmp`), asset path canonicalization rejecting `..` traversal, null bytes, and escapes outside `data/flutter_assets`, HTTP header CRLF (`\r`/`\n`) injection rejection, and numeric range validation (`volume`, `speed > 0`, `positionMs >= 0`).
- **Bounded frame allocations**: `FrameBuffer` validates `width * height * 4` with overflow-safe arithmetic and a strict upper memory cap before allocating RGBA buffers, protecting against malformed or adversarial media headers.
- **C/C++ compiler hardening**: Built with `-Wall -Wextra -Werror -Wformat=2 -Wformat-security -fstack-protector-strong` and `-D_FORTIFY_SOURCE=2` on optimized builds.
- **Sanitizer-verified native unit tests & pixel-verified integration tests**: Core C++ modules (`UriValidator`, `MissingPluginParser`, `FallbackPolicy`, `GlResourceTracker`, `FrameBuffer`, `EventQueue`) are tested under AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan), and headless Linux `integration_test` suites verify actual rendered RGBA color-bar pixels from `VideoPlayer` via `RepaintBoundary.toImage()`.
- **Thread marshaling & race-free events**: All GStreamer streaming/bus thread callbacks marshal onto the GTK/GLib main thread via `g_idle_add`, and a thread-safe FIFO `EventQueue` buffers early events until Dart subscribes to the per-player `EventChannel`.
- **Continuous CI & CodeQL auditing**: Automated Dart analysis/tests, `pana` & `pub publish --dry-run` checks, ASan/UBSan C++ tests, headless `xvfb-run` integration tests, Dependabot updates, and GitHub CodeQL (`cpp` and `actions`) scanning.

For a deeper technical dive into the wire protocol, C++ module layout, and threading model, see [doc/architecture.md](doc/architecture.md).

---

## Licenses & Third-Party Notices

| Component | License | Details |
| --- | --- | --- |
| **`video_player_linux`** (`Copyright 2026 Carlos Mendonça`) | `BSD-3-Clause` | [`LICENSE`](LICENSE) |
| **Dart / Flutter SDK & pub dependencies** (`video_player_platform_interface`, `flutter`, `meta`, `flutter_lints`, example deps) | `BSD-3-Clause` | [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) |
| **System dynamic runtime libraries** (GStreamer, GTK 3, optional `libepoxy` — dynamically linked/loaded from host or sandbox runtime, not bundled) | `LGPL-2.1-or-later` / `GPL` / `MIT` | [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) |
| **Bundled test clip** (`example/assets/sample.webm`, original synthetic VP8+Opus clip) | `BSD-3-Clause` | [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) |

---

## Disclaimer

Disclaimer: This is a personal project. The views, code, and opinions expressed here are my own and do not represent those of my current or past employers.

This project is an independent personal open-source project and is not affiliated with, endorsed by, or sponsored by Google LLC, the Flutter team, or the GStreamer / FreeDesktop project. "Flutter" and the Flutter logo are trademarks of Google LLC.

---

## Documentation & Community

- [GitHub Repository](https://github.com/CarlosMendonca/Flutter-VPL)
- [Issue Tracker](https://github.com/CarlosMendonca/Flutter-VPL/issues)
- [Architecture & Protocol Reference](doc/architecture.md)
- [Linux Distribution & Packaging Guide](doc/packaging.md)
- [Changelog](CHANGELOG.md)
- [Contributing Guide](CONTRIBUTING.md)
- [Security Policy](SECURITY.md)
- [Code of Conduct](CODE_OF_CONDUCT.md)
- [Third-Party Notices](THIRD_PARTY_NOTICES.md)
- [License (BSD 3-Clause)](LICENSE)
