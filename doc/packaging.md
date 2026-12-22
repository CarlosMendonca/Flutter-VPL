# Linux Distribution & Packaging Guide

Because `video_player_linux` dynamically links against the system or sandbox runtime's GStreamer stack, your packaging strategy determines which codecs and hardware accelerators are available to end users.

> **Important note on KDE Plasma 6 & minimal distributions:**
> GNOME-based distributions generally preinstall GStreamer base/good plugins, but **KDE Plasma 6**, minimal Debian/Ubuntu Server installs, Arch Linux, NixOS, and container images frequently ship **without** GStreamer plugins (or without `gstreamer-gl` / `gst-libav`). Always declare your GStreamer runtime dependencies explicitly in your package metadata.

---

## 1. Flatpak (Recommended for Cross-Distro Apps)

Flatpak provides the most consistent multimedia experience across Ubuntu, Fedora, Arch, openSUSE, SteamOS, and KDE Plasma 6 desktops:

- **`org.gnome.Platform`** ships GTK 3, GStreamer core, `base`, `good`, `bad`, and `gstreamer-gl`.
- **`org.freedesktop.Platform.ffmpeg-full`** (added via `add-extensions`) provides H.264, HEVC, AAC, and additional codecs consistently across every Linux distribution without violating distro packaging rules.

Example Flatpak manifest excerpt (`com.example.MyApp.yml`):

```yaml
app-id: com.example.MyApp
runtime: org.gnome.Platform
runtime-version: '47'
sdk: org.gnome.Sdk
command: my_app

finish-args:
  - --share=ipc
  - --share=network
  - --socket=fallback-x11
  - --socket=wayland
  - --socket=pulseaudio
  - --device=dri

add-extensions:
  org.freedesktop.Platform.ffmpeg-full:
    directory: lib/ffmpeg
    version: '24.08'
    add-ld-path: .
    no-autodownload: false
    autodelete: false

cleanup-commands:
  - mkdir -p /app/lib/ffmpeg
```

> Match the `org.freedesktop.Platform.ffmpeg-full` version to the Freedesktop SDK version underlying your chosen `org.gnome.Platform` runtime (for example, GNOME `47` -> Freedesktop `24.08`).

---

## 2. Snap

The Snapcraft `gnome` extension automatically bundles GTK 3, PulseAudio/PipeWire integration, and the GStreamer runtime stack.

Example `snapcraft.yaml` excerpt:

```yaml
name: my-flutter-app
base: core24
grade: stable
confinement: strict

apps:
  my-flutter-app:
    command: my_flutter_app
    extensions: [gnome]
    plugs:
      - network
      - audio-playback
      - opengl
      - home

parts:
  my-flutter-app:
    plugin: nil
    stage-packages:
      - gstreamer1.0-plugins-base
      - gstreamer1.0-plugins-good
      - gstreamer1.0-gl
      - gstreamer1.0-libav
```

---

## 3. Debian / Ubuntu (`.deb`)

Declare core GStreamer runtime libraries in `Depends` and optional codec/hardware-acceleration plugins in `Recommends` inside `debian/control`:

```control
Package: my-flutter-app
Architecture: amd64 arm64
Depends:
  ${shlibs:Depends},
  ${misc:Depends},
  libgstreamer1.0-0,
  libgstreamer-plugins-base1.0-0,
  gstreamer1.0-plugins-base,
  gstreamer1.0-plugins-good,
  gstreamer1.0-gl
Recommends:
  gstreamer1.0-plugins-bad,
  gstreamer1.0-plugins-ugly,
  gstreamer1.0-libav,
  gstreamer1.0-vaapi
```

*Why explicit `Depends`?* Even if `dpkg-shlibdeps` discovers `libgstreamer1.0-0` and `libgstreamer-plugins-base1.0-0` from ELF linkage, GStreamer loads demuxers, decoders, and GL elements (`glupload`, `glcolorconvert`) dynamically via `dlopen`. Declaring `gstreamer1.0-plugins-base`, `gstreamer1.0-plugins-good`, and `gstreamer1.0-gl` guarantees they are installed on KDE Plasma 6 and minimal Debian/Ubuntu systems.

---

## 4. Fedora / RHEL / openSUSE (`.rpm`)

Declare runtime GStreamer plugin packages explicitly in your `.spec` file:

```spec
Requires:       gstreamer1
Requires:       gstreamer1-plugins-base
Requires:       gstreamer1-plugins-good
Recommends:     gstreamer1-plugins-bad-free
Recommends:     gstreamer1-vaapi
Suggests:       gstreamer1-libav
Suggests:       gstreamer1-plugins-ugly
```

*(On Fedora, `gstreamer1-libav` and `gstreamer1-plugins-ugly` live in RPM Fusion Free; marking them as `Suggests:` ensures clean installation on stock Fedora while letting users install patent-encumbered codecs when needed.)*

---

## 5. Arch Linux (`PKGBUILD`)

```bash
depends=(
  'gtk3'
  'gstreamer'
  'gst-plugins-base'
  'gst-plugins-base-libs'
  'gst-plugins-good'
)
optdepends=(
  'gst-plugins-bad: adaptive streaming (HLS/DASH) and extra formats'
  'gst-plugins-ugly: additional patent-encumbered demuxers/decoders'
  'gst-libav: FFmpeg-based H.264/HEVC/AAC software decoding'
  'gst-plugin-va: VA-API hardware video decoding on Intel/AMD GPUs'
)
```

---

## 6. Headless CI, Containers & Software Fallback

When running automated tests or deploying in containers/VMs without GPU acceleration or an audio server:

- Set `VIDEO_PLAYER_LINUX_RENDERER=software` to bypass OpenGL texture sharing and force `FlPixelBufferTexture` CPU rendering immediately.
- If no PipeWire/PulseAudio/ALSA audio device is available, `video_player_linux` automatically routes audio to GStreamer's `fakesink` so video playback still succeeds.
- Wrap Flutter Linux test runs with `xvfb-run -a -s "-screen 0 1280x720x24"`.
