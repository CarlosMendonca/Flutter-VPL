# Security Policy

## Supported Versions

The following versions of `video_player_linux` currently receive security updates:

| Version | Supported |
| --- | --- |
| `0.1.x` | :white_check_mark: Yes |

---

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub issues, discussions, or pull requests.**

Instead, please report them privately using one of the following channels:

1. **GitHub Private Vulnerability Reporting (Preferred)**: Submit a private advisory directly through [GitHub Security Advisories for `CarlosMendonca/video_player_linux`](https://github.com/CarlosMendonca/video_player_linux/security/advisories/new) (**Security -> Advisories -> Report a vulnerability**).
2. **Direct Maintainer Contact**: If private vulnerability reporting is unavailable on a mirror or fork, contact the repository owner (`CarlosMendonca` via [GitHub](https://github.com/CarlosMendonca/video_player_linux)) with `[SECURITY] video_player_linux` in the subject line.

### What to Include
- A clear description of the vulnerability and its potential impact.
- Minimal reproduction steps, proof-of-concept media/URI payload, or stack trace / sanitizer output (ASan/UBSan).
- Affected `video_player_linux` version, Linux distribution, GStreamer version (`gst-launch-1.0 --version`), and display server (Wayland/X11).

### Response Expectations
- This is a personal open-source project maintained on a **best-effort basis** with no formal SLA or bug bounty program.
- Reports are triaged as promptly as possible, and we aim to release a patched version and publish a GitHub Security Advisory in coordination with the reporter before public disclosure.

---

## Threat Model & Security Boundaries

Media players routinely process untrusted input from remote servers, user-selected local files, and adaptive streaming manifests. `video_player_linux` applies defense-in-depth across the Dart and native C++ boundaries:

### 1. Untrusted Media URIs, Assets & HTTP Headers
- **URI scheme allowlist**: Both Dart and native C++ (`uri_validator`) restrict playback URIs to an explicit allowlist (`http`, `https`, `file`, `rtsp`, `rtmp`), rejecting dangerous or unsupported schemes (such as `javascript:`, `data:`, or empty URIs).
- **Asset path-traversal defense**: Bundled Flutter asset lookups reject `..` segments, leading slashes, and embedded NUL bytes, and canonicalize resolved paths to guarantee they remain strictly inside the application's `data/flutter_assets` directory.
- **HTTP header sanitization**: Custom HTTP header keys and values forwarded to `souphttpsrc` are validated to block CRLF (`\r`/`\n`) injection and control characters.
- **Numeric input validation**: Volume, playback speed (`> 0`, finite), and seek positions (`>= 0`) are bounds-checked on both sides of the platform channel.

### 2. Memory Safety & Resource Bounds
- **Bounded RGBA frame allocations**: The software fallback `FrameBuffer` validates frame dimensions using overflow-checked arithmetic before allocating `width * height * 4` byte buffers, preventing integer-overflow or OOM denial-of-service from malformed stream metadata.
- **Compiler hardening**: Native code compiles with `-Wall -Wextra -Werror -Wformat=2 -Wformat-security -fstack-protector-strong`, and `-D_FORTIFY_SOURCE=2` on optimized builds.
- **Continuous sanitizer & static analysis**: Native unit tests run under AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan) on every PR, alongside GitHub CodeQL analysis (`cpp` and `actions`).
- **Thread safety**: GStreamer callbacks never call Flutter engine APIs directly from streaming threads; all channel and texture notifications marshal safely onto the GLib/GTK main loop.

### 3. System GStreamer & Codec Trust Boundary
- `video_player_linux` dynamically links against the **host OS or sandbox runtime's GStreamer libraries and codec plugins** (e.g., `gstreamer1.0-plugins-base`, `good`, `bad`, `ugly`, `libav`).
- Vulnerabilities inside upstream GStreamer demuxers, parsers, or codec libraries (such as FFmpeg/`gst-libav`) are outside the source tree of this plugin.
- **Recommendation for app distributors**: Keep your distribution's GStreamer packages patched—or package your application with **Flatpak** (`org.gnome.Platform` + `org.freedesktop.Platform.ffmpeg-full`) or **Snap** (`gnome` extension) to combine sandbox isolation with timely upstream multimedia security updates.
- Upstream GStreamer security advisories are tracked at [gstreamer.freedesktop.org/security](https://gstreamer.freedesktop.org/security/).
