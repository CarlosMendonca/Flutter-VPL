# Architecture & Protocol Reference

This document describes the internal architecture of `video_player_linux`, the Dart <-> Native platform channel protocol, the tiered fallback state machine, and the threading and security model.

---

## High-Level Architecture

```mermaid
flowchart TD
  App["Flutter App (package:video_player)"] --> Dart["VideoPlayerLinux (lib/video_player_linux.dart)"]
  Dart --> ValidatorDart["Dart Input Validation & Error Decoding"]
  ValidatorDart --> MC["MethodChannel: plugins.flutter.io/video_player_linux"]
  ValidatorDart --> EC["EventChannel: plugins.flutter.io/video_player_linux/videoEvents<id>"]

  MC --> Plugin["VideoPlayerLinuxPlugin (linux/src/video_player_linux_plugin.cc)"]
  EC --> EQ["EventQueue (FIFO buffer until listen_cb)"]
  Plugin --> NativeVal["UriValidator (scheme allowlist, asset canonicalization, CRLF guard)"]
  Plugin --> Player["GstVideoPlayer (playbin3 -> playbin fallback)"]

  Player --> Policy["FallbackPolicy State Machine"]
  Player --> Missing["MissingPluginParser (gstpbutils -> missing_codec + hints)"]
  Player --> Audio["Audio Sink (autoaudiosink -> fakesink fallback)"]

  Policy -->|"Tier 1 (auto/gl + hardware EGL + HAVE_GSTREAMER_GL=1)"| GL["GlTexture (FlTextureGL + wrapped Flutter EGL GstGLContext)"]
  Policy -->|"Tier 2 (software GL / fallback / software / HAVE_GSTREAMER_GL=0)"| PB["PixelBufferTexture (FlPixelBufferTexture + FrameBuffer)"]

  GL --> Registrar["FlTextureRegistrar"]
  PB --> Registrar
  Player -->|"g_idle_add (GLib main thread)"| EQ
```

---

## Module Layout

### Dart Layer (`lib/`)
- `lib/video_player_linux.dart`: Public federated entry point exporting `VideoPlayerLinux`, diagnostic types (`VideoPlayerLinuxDiagnostics`, `VideoPlayerLinuxRendererType`, `LinuxRendererFallbackEvent`), and structured error helpers (`MissingCodecException`, `VideoPlayerLinuxErrorCode`, `VideoPlayerLinuxErrorDetails`, `isMissingCodecError`, `isRendererFallbackFailedError`, `tryParseLinuxErrorDetails`).
- `lib/src/video_player_linux.dart`: `VideoPlayerLinux` platform implementation (`VideoPlayerPlatform` subclass registered automatically via `dartPluginClass: VideoPlayerLinux`), plus `getDiagnostics`, `lastKnownDiagnosticsFor`, and `rendererFallbackEventsFor`.
- `lib/src/input_validation.dart`: Dart-side defense-in-depth validation for URI schemes, asset path traversal, HTTP header CRLF sanitization, numeric bounds, and track IDs.
- `lib/src/errors.dart`: `MissingCodecException`, error predicates, and `PlatformException` message normalization.
- `lib/src/messages.dart`: Strongly typed wire protocol definitions, channel/method/error constants, immutable payload/response models, sealed `LinuxVideoEvent` hierarchy, and audio/video track parsers.

### Native C++17 Layer (`linux/`)

The native layer is split into **pure-C++ testable core modules** under `linux/src/` (zero GStreamer/GTK header dependency, unit-tested directly under ASan/UBSan via `linux/test/CMakeLists.txt`) and **Flutter/GStreamer integration modules**:

| Module | Dependencies | Responsibility |
| --- | --- | --- |
| `linux/src/uri_validator.{h,cc}` | C++17 stdlib | URI scheme allowlist (`http`, `https`, `file`, `rtsp`, `rtmp`), asset path canonicalization inside `data/flutter_assets`, HTTP header CRLF sanitization, numeric bounds checks. |
| `linux/src/missing_plugin_parser.{h,cc}` | C++17 stdlib | Parses GStreamer `missing-plugin` descriptions into structured `missingPlugins` + Linux distro install hints (`apt`, `dnf`, `pacman`, `emerge`, `nix`, Flatpak) and maps `GError` domains/codes to protocol error codes. |
| `linux/src/fallback_policy.{h,cc}` | C++17 stdlib | Tiered renderer selection (`VIDEO_PLAYER_LINUX_RENDERER=auto\|gl\|software`), software GL renderer detection (`llvmpipe`, `softpipe`, `swrast`, `lavapipe`, `swiftshader`, Mesa software env vars), raster-thread EGL probe evaluation, GL -> pixel buffer downgrade state, single-retry HW -> SW decoder fallback, audio sink -> `fakesink` fallback. |
| `linux/src/gl_resource_tracker.{h,cc}` | C++17 stdlib | Context-scoped deferred OpenGL texture deleter (`(EGLDisplay, EGLContext)` keyed) ensuring Flutter-owned GL textures are reclaimed only when their owning EGL context is current on the raster thread. |
| `linux/src/frame_buffer.{h,cc}` | C++17 stdlib | Thread-safe triple-buffered RGBA pixel buffer with overflow-checked `width * height * 4` bounds for `FlPixelBufferTexture::copy_pixels`. |
| `linux/src/event_queue.{h,cc}` | C++17 stdlib | Thread-safe FIFO event/error queue buffering native events emitted prior to Dart `EventChannel` subscription and flushing them in order on `listen_cb`. |
| `linux/src/gl_texture.{h,cc}` | Flutter Linux + `gstreamer-gl-1.0` | `FlTextureGL` subclass that lazily probes Flutter's real raster-thread `EGLDisplay`/`EGLContext` (no GDK cross-context sharing), wraps hardware EGL contexts into `GstGLContext`, waits on `GstGLSyncMeta`, validates `glIsTexture()`, restores GL unpack/binding state, and delegates cleanup via `gl_resource_tracker`. Compiled only when `HAVE_GSTREAMER_GL=1`. |
| `linux/src/pixel_buffer_texture.{h,cc}` | Flutter Linux | `FlPixelBufferTexture` subclass reading triple-buffered RGBA frames from `FrameBuffer`. |
| `linux/src/gst_video_player.{h,cc}` | GStreamer + GLib | Manages `playbin3` (with `playbin` fallback), `souphttpsrc` headers, looping, playback speed, volume, seeking, buffering ranges, track inspection/selection, `missing-plugin` bus interception, and diagnostics snapshots. |
| `linux/src/video_player_linux_plugin.cc` | Flutter Linux | `FlPluginRegistrar` entry point, `FlMethodChannel` dispatch, per-player `FlEventChannel` lifecycle, hot-restart cleanup on `init`. |

---

## Tiered Fallback Decision Flow

```mermaid
flowchart TD
  Start["Create Player"] --> Env{"VIDEO_PLAYER_LINUX_RENDERER=software,<br/>HAVE_GSTREAMER_GL=0, headless,<br/>Mesa software env, or cached SW GL?"}
  Env -->|"Yes"| Tier2["Tier 2: FlPixelBufferTexture (RGBA appsink)"]
  Env -->|"No (auto or gl)"| SafeStart["Register FlTextureGL + safe-start CPU RGBA appsink"]
  SafeStart --> Probe["First FlTextureGL::populate() on raster thread:<br/>probe Flutter EGLDisplay/EGLContext & GL_RENDERER"]
  Probe -->|"Software GL (llvmpipe/softpipe/swrast/lavapipe/swiftshader)<br/>or missing EGL context"| CacheSW["Cache SW/unavailable GL & emit rendererFallback"] --> Tier2
  Probe -->|"Hardware GPU EGL context"| WrapGL["Wrap Flutter EGL into GstGLContext & upgrade to<br/>glupload ! glcolorconvert (memory:GLMemory)"]
  WrapGL -->|"Success + GstGLSyncMeta + glIsTexture() == TRUE"| Tier1["Tier 1 Active (gl_texture)"]
  WrapGL -->|"GL upgrade / glIsTexture() failure"| EmitFB["Emit rendererFallback event"] --> Tier2

  Tier1 --> Preroll{"Pipeline Preroll"}
  Tier2 --> Preroll
  Preroll -->|"Missing plugin msg"| ErrCodec["Emit PlatformException: missing_codec"]
  Preroll -->|"HW decode failure (first attempt)"| RetrySW["Skip HW decoders (va*/vaapi*/nv*/v4l2*) via per-player autoplug-select -> 1x Retry"]
  RetrySW --> Preroll
  Preroll -->|"Audio sink unavailable"| FakeAudio["Route audio-sink -> fakesink"] --> Ready["Emit initialized event"]
  Preroll -->|"Success"| Ready
```

---

## Threading Model & Race-Free `EventChannel` Delivery

GStreamer runs demuxing, decoding, and pad callbacks on internal streaming threads, while Flutter Linux (`FlMethodChannel`, `FlEventChannel`, `FlTextureRegistrar`) requires channel operations on the **GTK/GLib main thread**.

1. **Main-thread marshaling**: GStreamer bus watches and `appsink` callbacks never invoke Flutter channel APIs directly from worker threads. Frame uploads copy into the mutex-protected `FrameBuffer` (or update the GL texture state) and notify Flutter via `g_idle_add` on the default `GMainContext`.
2. **Eliminating `EventChannel` subscription races**: A fast local asset can preroll and emit `initialized` (or an error like `missing_codec`) *before* Dart calls `EventChannel.receiveBroadcastStream().listen(...)`. To prevent dropped events, the native plugin registers `plugins.flutter.io/video_player_linux/videoEvents<playerId>` *before* `create` resolves and stores early events in `EventQueue`:

```mermaid
sequenceDiagram
  participant Dart as VideoPlayerLinux (Dart)
  participant Native as VideoPlayerLinuxPlugin (C++)
  participant Gst as GStreamer Pipeline

  Dart->>Native: MethodChannel.invoke('create', args)
  Native->>Native: Register EventChannel videoEvents<id>
  Native->>Gst: Build pipeline & begin preroll
  Native-->>Dart: {playerId, textureId}
  Gst-->>Native: Preroll complete (before Dart listens)
  Native->>Native: EventQueue.push(initialized)
  Dart->>Native: EventChannel.listen() -> listen_cb
  Native->>Native: Flush EventQueue FIFO
  Native-->>Dart: {event: 'initialized', ...}
```

---

## Dart <-> Native Wire Protocol

Both channels use `StandardMethodCodec` (`FlStandardMethodCodec`).

### Channels
- Control `MethodChannel`: `plugins.flutter.io/video_player_linux`
- Per-player `EventChannel`: `plugins.flutter.io/video_player_linux/videoEvents<playerId>`

### Control Methods

| Method | Arguments | Return Value |
| --- | --- | --- |
| `init` | `null` | `null` (disposes all active players for hot restart; initializes GStreamer) |
| `create` | `{sourceType, uri, asset, packageName, formatHint, httpHeaders, backBufferDurationMs}` | `{playerId: int, textureId: int}` |
| `dispose` | `{playerId: int}` | `null` |
| `setLooping` | `{playerId: int, looping: bool}` | `null` |
| `play` | `{playerId: int}` | `null` |
| `pause` | `{playerId: int}` | `null` |
| `setVolume` | `{playerId: int, volume: double}` | `null` |
| `setPlaybackSpeed` | `{playerId: int, speed: double}` | `null` (`speed > 0`) |
| `seekTo` | `{playerId: int, positionMs: int}` | `null` |
| `getPosition` | `{playerId: int}` | `int` (milliseconds, `>= 0`) |
| `setMixWithOthers` | `{mixWithOthers: bool}` | `null` |
| `setAllowBackgroundPlayback` | `{allowBackgroundPlayback: bool}` | `null` |
| `setPreventsDisplaySleep` | `{playerId: int, preventsDisplaySleep: bool}` | `null` |
| `getAudioTracks` | `{playerId: int}` | `List<Map>` (`id`, `label`, `language`, `isSelected`, `bitrate`, `sampleRate`, `channelCount`, `codec`) |
| `selectAudioTrack` | `{playerId: int, trackId: String}` | `null` |
| `getVideoTracks` | `{playerId: int}` | `List<Map>` (`id`, `isSelected`, `label`, `bitrate`, `width`, `height`, `frameRate`, `codec`) |
| `selectVideoTrack` | `{playerId: int, trackId: String?}` | `null` (`null` = auto) |
| `getDiagnostics` | `{playerId: int}` | `{playerId, textureId, rendererType, fallbackReason, gstreamerVersion, videoCodec, audioCodec, isLive, hardwareAccelerated}` |

### EventChannel Payloads

| `'event'` Discriminator | Payload Fields |
| --- | --- |
| `initialized` | `duration` (ms), `width`, `height`, `rotationCorrection` (`0\|90\|180\|270`), `rendererType`, `fallbackReason`, `isLive`, `videoCodec`, `audioCodec`, `hardwareAccelerated` |
| `completed` | *(none)* |
| `bufferingStart` | *(none)* |
| `bufferingEnd` | *(none)* |
| `bufferingUpdate` | `values: List<List<int>>` (`[[startMs, endMs], ...]`) |
| `isPlayingStateUpdate` | `isPlaying: bool` |
| `rendererFallback` | `fromRenderer`, `toRenderer`, `reason` |

### Canonical Error Codes (`PlatformException.code`)

Every error emitted over `MethodChannel` or `EventChannel` carries a non-null, non-empty `message` and an optional structured `details` map (`gstreamerDomain`, `gstreamerCode`, `debugInfo`, `missingPlugins`, `suggestedPackages`, `rendererType`, `sourceUri`):

| Code | Meaning |
| --- | --- |
| `missing_codec` | Required GStreamer demuxer/parser/decoder plugin is missing. |
| `renderer_fallback_failed` | Primary GL texture failed and fallback pixel-buffer initialization also failed. |
| `gstreamer_init_failed` | GStreamer or core elements (`playbin`/`appsink`) could not be initialized. |
| `source_not_found` | Requested local file, asset, or remote resource could not be opened. |
| `network_error` | Network transport, DNS, TLS, timeout, or HTTP error. |
| `decode_error` | Media demuxing, container parsing, or frame decoding failed. |
| `unsupported_source` | Requested `DataSourceType` (e.g., `contentUri`) or URI scheme is unsupported. |
| `invalid_player_id` | Unknown or already-disposed `playerId`. |
| `invalid_argument` | Missing, malformed, or out-of-range method argument. |
| `playback_error` | General GStreamer pipeline or state-transition error. |
