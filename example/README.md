# video_player_linux_example

Demonstrates how to use `package:video_player` on Linux backed by the
`video_player_linux` federated plugin (GStreamer).

Because `video_player_linux` registers itself automatically via Flutter's
federated plugin mechanism (`dartPluginClass: VideoPlayerLinux`,
`pluginClass: VideoPlayerLinuxPlugin`), this app uses standard
`VideoPlayerController` and `VideoPlayer` widgets with zero manual plugin
initialization boilerplate.

## Features

- **Source selector**:
  - **Network**: Preset open-source sample stream plus an editable URL field.
  - **Local file**: File path input with existence validation.
  - **Bundled asset**: Plays the included `assets/sample.webm` (VP8 + Opus).
- **Playback controls**: Play/Pause, seek bar with current position, duration,
  and buffered ranges, volume slider with mute toggle, playback speed selector
  (`0.5x`, `1.0x`, `1.5x`, `2.0x`), and loop switch.
- **Error UX**: Structured error banner that parses `missing_codec`
  `PlatformException` details and displays missing GStreamer plugins and
  suggested Linux distro install commands.
- **Diagnostics card**: Shows the active renderer tier (`gl_texture` vs
  `pixel_buffer`), fallback reason, GStreamer version, detected video/audio
  codecs, and hardware acceleration status.

## Running on Linux

```bash
cd example
flutter run -d linux
```

### Testing Software Fallback Rendering

To force the software pixel-buffer fallback renderer (`FlPixelBufferTexture` /
`pixel_buffer`) instead of the OpenGL texture path (`FlTextureGL` /
`gl_texture`), set `VIDEO_PLAYER_LINUX_RENDERER=software`:

```bash
VIDEO_PLAYER_LINUX_RENDERER=software flutter run -d linux
```

## Running Tests

### Widget tests

```bash
cd example
flutter test
```

### Integration tests (headless Linux CI)

```bash
cd example
xvfb-run -a flutter test integration_test/video_player_test.dart -d linux
```
