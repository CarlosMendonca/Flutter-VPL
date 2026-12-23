# Linux Distribution & Packaging Guide

Because `video_player_linux` dynamically links against the system or sandbox runtime's GStreamer stack, your packaging strategy determines which codecs and hardware accelerators are available to end users.

> **Important note on KDE Plasma 6 & minimal distributions:**
> GNOME-based distributions generally preinstall GStreamer base/good plugins, but **KDE Plasma 6**, minimal Debian/Ubuntu Server installs, Arch Linux, Gentoo, NixOS, and container images frequently ship **without** GStreamer plugins (or without `gstreamer-gl` / `gst-libav`). Always declare your GStreamer runtime dependencies explicitly in your package metadata.

---

## Support Policy & CI Matrix

`video_player_linux` follows a **latest-only Linux support policy**: it targets the **latest stable and rolling Linux distributions** (`ubuntu-latest`, `debian:stable`, `fedora:latest`, `archlinux:latest`, and rolling Nix `flake.nix` / `devenv.nix`). Backward compatibility with older or legacy LTS distributions is **not guaranteed or CI-tested** and is left as an exercise to the user or packager.

| Tier | Targets | Verification Scope | Cadence / Workflow |
| --- | --- | --- | --- |
| **CI-verified (Primary)** | `ubuntu-latest` | Dart format/analyze/tests, `pana` & `pub publish --dry-run`, C++17 native unit tests (ASan + UBSan + LSan), Flutter Linux build & headless `xvfb-run` integration tests (`auto` & `software` renderers), CodeQL (`cpp` & `actions`) | Every push & PR ([`ci.yml`](../.github/workflows/ci.yml), [`codeql.yml`](../.github/workflows/codeql.yml)) |
| **CI-verified (Distro Matrix)** | `debian:stable-slim`, `archlinux:latest` | Documented dependency installation, `pkg-config` & `gst-inspect-1.0` verification, C++17 native unit tests (ASan + UBSan) | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](../.github/workflows/distro-matrix.yml)) |
| **CI-verified (Distro Matrix + E2E)** | `fedora:latest` | Documented dependency installation, `pkg-config` & `gst-inspect-1.0` verification, C++17 native unit tests (ASan + UBSan), full Flutter Linux build & headless `xvfb-run` integration tests (`auto` & `software` renderers) | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](../.github/workflows/distro-matrix.yml)) |
| **CI-verified (Nix Eval)** | Nix ([`flake.nix`](../flake.nix) + [`devenv.nix`](../devenv.nix)) | Derivation & environment evaluation for both `x86_64-linux` and `aarch64-linux` | Weekly & on `linux/` / Nix PRs ([`distro-matrix.yml`](../.github/workflows/distro-matrix.yml)) |
| **Community-tested / Best-effort** | Gentoo Linux, ARM64 (`aarch64-linux`) runtime, Flatpak / Snap runtimes, older / legacy LTS distros | Packaging guidance & best-effort community reports (older LTS compatibility is left to the user or packager) | Community / best-effort |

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

## 6. NixOS (First-Class)

NixOS does not populate global `/usr/lib/gstreamer-1.0` or `/usr/lib/pkgconfig` directories. `video_player_linux` supports NixOS as a first-class target for both pure-flake (`nix develop`) and `devenv` (`devenv shell`) workflows as well as production app packaging with `pkgs.flutter.buildFlutterApplication`.

> **GStreamer 1.28+ VA-API note:** `gst_all_1.gst-vaapi` was removed in GStreamer 1.28 / `nixpkgs`. Hardware VA-API decoding is now provided by the modern `gst-va` plugin included inside `gst_all_1.gst-plugins-bad`.

### Development Shell without `devenv` (`flake.nix`)

This repository ships a zero-extra-input [`flake.nix`](../flake.nix) supporting both `x86_64-linux` and `aarch64-linux` via `pkgs.mkShell`:

```bash
nix develop
```

For a downstream Flutter application using `video_player_linux`, a minimal `flake.nix` development shell looks like this:

```nix
{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { nixpkgs, ... }:
    let
      forAllSystems = f: nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ]
        (system: f { pkgs = import nixpkgs { inherit system; }; });
    in {
      devShells = forAllSystems ({ pkgs }:
        let
          gstPackages = with pkgs.gst_all_1; [
            gstreamer
            gst-plugins-base
            gst-plugins-good
            # GStreamer 1.28+ provides VA-API via gst-va inside gst-plugins-bad
            # (gst-vaapi was removed in GStreamer 1.28).
            gst-plugins-bad
            gst-plugins-ugly
            gst-libav
          ];
        in {
          default = pkgs.mkShell {
            nativeBuildInputs = with pkgs; [ flutter cmake ninja clang pkg-config ];
            # libunwind and elfutils (libdw) are listed in gstreamer-1.0.pc's Requires.private.
            buildInputs = with pkgs; [ gtk3 libepoxy libunwind elfutils ] ++ gstPackages;
            shellHook = ''
              export GST_PLUGIN_SYSTEM_PATH_1_0="${pkgs.lib.makeSearchPath "lib/gstreamer-1.0" gstPackages}''${GST_PLUGIN_SYSTEM_PATH_1_0:+:$GST_PLUGIN_SYSTEM_PATH_1_0}"
            '';
          };
        });
    };
}
```

### Development Shell with `devenv` (`devenv.nix` + `devenv.yaml`)

This repository also ships [`devenv.nix`](../devenv.nix) and [`devenv.yaml`](../devenv.yaml):

```bash
devenv shell
```

**Why `PKG_CONFIG_PATH`, `GST_PLUGIN_SYSTEM_PATH_1_0`, and `LD_LIBRARY_PATH` must be set explicitly in `devenv`:**
Unlike `pkgs.mkShell`'s `buildInputs`, adding libraries to `devenv`'s `packages` list does **not** run Nix's `pkg-config` and GStreamer setup hooks to populate search paths automatically. Without explicit `env.*` configuration, CMake `pkg_check_modules` fails to find `gstreamer-1.0` / `gstreamer-gl-1.0` / `epoxy` (or warns about missing transitive `Requires.private` modules such as `libunwind` and `libdw` from `elfutils`), and runtime GStreamer playback fails with `missing_codec`.

In `devenv.nix`, collect transitive `propagatedBuildInputs` `.dev` outputs (including `libunwind` and `elfutils`), expose both `lib/pkgconfig` and `share/pkgconfig` in `PKG_CONFIG_PATH`, and set `GST_PLUGIN_SYSTEM_PATH_1_0`, `LD_LIBRARY_PATH`, and `CMAKE_PREFIX_PATH` explicitly:

```nix
{ pkgs, lib, ... }:
let
  gstPackages = with pkgs.gst_all_1; [
    gstreamer
    gst-plugins-base
    gst-plugins-good
    # GStreamer 1.28+ provides VA-API via gst-va inside gst-plugins-bad
    # (gst-vaapi was removed in GStreamer 1.28).
    gst-plugins-bad
    gst-plugins-ugly
    gst-libav
  ];

  collectPropagated =
    drvs:
    let
      toNodes =
        list:
        map (
          drv:
          let
            dev = lib.getDev drv;
          in
          {
            key = dev.outPath;
            inherit drv dev;
          }
        ) (lib.filter lib.isDerivation (lib.flatten list));
    in
    map (item: item.dev) (
      builtins.genericClosure {
        startSet = toNodes drvs;
        operator =
          { drv, dev, ... }:
          toNodes [
            (drv.propagatedBuildInputs or [ ])
            (drv.propagatedNativeBuildInputs or [ ])
            (dev.propagatedBuildInputs or [ ])
            (dev.propagatedNativeBuildInputs or [ ])
          ];
      }
    );

  devDeps = with pkgs; [
    gtk3
    glib
    pango
    cairo
    gdk-pixbuf
    harfbuzz
    at-spi2-core
    libepoxy
    libglvnd
    # Listed in gstreamer-1.0.pc's Requires.private.
    libunwind
    elfutils
    gst_all_1.gstreamer
    gst_all_1.gst-plugins-base
  ];

  pkgConfigPackages = collectPropagated devDeps;
in {
  packages = with pkgs; [
    flutter cmake ninja clang pkg-config gtk3 libepoxy libunwind elfutils
  ] ++ gstPackages;

  env = {
    PKG_CONFIG_PATH = lib.concatStringsSep ":" [
      (lib.makeSearchPath "lib/pkgconfig" pkgConfigPackages)
      (lib.makeSearchPath "share/pkgconfig" pkgConfigPackages)
    ];
    GST_PLUGIN_SYSTEM_PATH_1_0 = lib.makeSearchPath "lib/gstreamer-1.0" gstPackages;
    LD_LIBRARY_PATH = lib.makeLibraryPath ([ pkgs.gtk3 pkgs.glib pkgs.libepoxy ] ++ gstPackages);
    CMAKE_PREFIX_PATH = lib.concatMapStringsSep ":" (p: "${p}") pkgConfigPackages;
  };
}
```

### Packaging a NixOS App (`buildFlutterApplication`)

When packaging a Flutter app for NixOS with `pkgs.flutter.buildFlutterApplication`, include `wrapGAppsHook3` in `nativeBuildInputs` and your desired `gst_all_1.*` packages in `buildInputs`. `wrapGAppsHook3` automatically wraps the installed binary with `GST_PLUGIN_SYSTEM_PATH_1_0` and GTK environment variables derived from `buildInputs`:

```nix
{ pkgs, ... }:
pkgs.flutter.buildFlutterApplication {
  pname = "my-flutter-app";
  version = "1.0.0";
  src = ./.;

  pubspecLock = pkgs.lib.importJSON ./pubspec.lock.json;

  nativeBuildInputs = with pkgs; [
    pkg-config
    wrapGAppsHook3
  ];

  buildInputs = with pkgs; [
    gtk3
    libepoxy
  ] ++ (with pkgs.gst_all_1; [
    gstreamer
    gst-plugins-base
    gst-plugins-good
    # GStreamer 1.28+ provides VA-API via gst-va inside gst-plugins-bad
    # (gst-vaapi was removed in GStreamer 1.28).
    gst-plugins-bad
    gst-plugins-ugly
    gst-libav
  ]);
}
```

### NixOS Troubleshooting (`missing_codec` on Compiled Apps)

If a compiled Flutter binary launches cleanly on NixOS but immediately reports `PlatformException(code: 'missing_codec', ...)` when opening a video, GStreamer could not locate its plugin `.so` files because `GST_PLUGIN_SYSTEM_PATH_1_0` is empty outside a Nix dev shell or wrapper:

```bash
# 1. Check whether GStreamer plugin paths are exported in your environment
echo "$GST_PLUGIN_SYSTEM_PATH_1_0"

# 2. Verify GStreamer can find core elements and decoders
gst-inspect-1.0 playbin3
gst-inspect-1.0 avdec_h264
```

**Fixes:**
- During development, always run `flutter run` or compiled binaries from inside `nix develop` or `devenv shell`.
- For installed packages, ensure `wrapGAppsHook3` is listed in `nativeBuildInputs` alongside `gst_all_1.*` in `buildInputs` (or pass `--prefix GST_PLUGIN_SYSTEM_PATH_1_0 : ...` via `makeWrapper`).

---

## 7. Gentoo Linux (First-Class)

### Build & Runtime Packages (`emerge`)

```bash
# Required build & core runtime libraries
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

### Required & Recommended USE Flags

Configure Portage USE flags (for example in `/etc/portage/package.use/video_player_linux`):

```text
# Enables gstreamer-gl-1.0 for Tier 1 zero-copy FlTextureGL rendering
media-libs/gst-plugins-base opengl egl wayland X

# Optional hardware video decoding on Intel/AMD GPUs
media-libs/gst-plugins-bad vaapi
media-plugins/gst-plugins-vaapi egl wayland X

# Audio sink integration (choose PipeWire or PulseAudio to match your system)
media-video/pipewire gstreamer
# or: emerge media-plugins/gst-plugins-pulse
```

- **Automatic software fallback on `-opengl`**: If `media-libs/gst-plugins-base` is compiled with `-opengl` (so `gstreamer-gl-1.0` is absent), `video_player_linux`'s CMake build logs a warning and compiles cleanly with `HAVE_GSTREAMER_GL=0`, automatically using the Tier 2 `FlPixelBufferTexture` software renderer.
- **Audio backends**: Enable `pipewire` (`media-video/pipewire[gstreamer]`) or `pulseaudio` (`media-plugins/gst-plugins-pulse`). On headless systems without an audio daemon, `video_player_linux` falls back to `fakesink`.

### Sample Gentoo Ebuild `BDEPEND` / `DEPEND` / `RDEPEND`

```bash
BDEPEND="
	dev-build/cmake
	dev-build/ninja
	virtual/pkgconfig
"

DEPEND="
	x11-libs/gtk+:3
	media-libs/libepoxy
	media-libs/gstreamer:1.0
	media-libs/gst-plugins-base:1.0[opengl?]
"

RDEPEND="
	${DEPEND}
	media-libs/gst-plugins-good:1.0
	media-plugins/gst-plugins-soup:1.0
	media-libs/gst-plugins-bad:1.0
	media-libs/gst-plugins-ugly:1.0
	media-plugins/gst-plugins-libav:1.0
	vaapi? ( media-plugins/gst-plugins-vaapi:1.0 )
"
```

---

## 8. AppImage (Not Implemented — What It Would Take & Caveats)

> **Status: Not Implemented.** AppImage packaging is **not implemented or officially supported** by `video_player_linux`.

Distributing a GStreamer-backed Flutter application as a portable AppImage requires choosing between two difficult architectural trade-offs:

1. **Dynamically linking host GStreamer**: Keeps the AppImage small, but exposes the app to GStreamer and GLib ABI drift across distributions and breaks out of the box on minimal installs, KDE Plasma 6 spins, NixOS, or distros missing `gst-plugins-good`, `gstreamer-gl`, or `gst-libav`.
2. **Bundling GStreamer inside the AppImage**: Requires packaging `libgstreamer-1.0`, `libgst*` support libraries, every required plugin `.so` (`base`, `good`, `bad`, `ugly`, `libav`), **and** the `gst-plugin-scanner` helper binary inside `$APPDIR`. It also requires a custom `AppRun` wrapper that exports:
   - `GST_PLUGIN_SYSTEM_PATH_1_0="$APPDIR/usr/lib/gstreamer-1.0"`
   - `GST_PLUGIN_SCANNER="$APPDIR/usr/libexec/gstreamer-1.0/gst-plugin-scanner"`
   - an isolated `GST_REGISTRY_1_0` cache path (e.g., under `$XDG_CACHE_HOME`) so host and bundled plugin registries never collide

   while **carefully excluding** host GPU, windowing, and C-runtime libraries (`libGL`, `libEGL`, `libva`, `libwayland-*`, `libX11`, `libc`, `libstdc++`) so OpenGL and VA-API drivers stay ABI-compatible with the host system's Mesa/kernel stack.

### Caveats

- **Binary size bloat**: Bundling GStreamer, plugin sets, and FFmpeg (`gst-libav`) adds tens of megabytes to every AppImage, eroding the lightweight system-GStreamer rationale of `video_player_linux`.
- **Licensing & patent bundling burden**: Redistributing `gst-plugins-ugly`, `gst-libav`, and FFmpeg shifts LGPL/GPL source-offer compliance and patent-encumbered codec redistribution responsibility onto each app publisher (see [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md)).
- **Maintenance fragility**: Cross-distro `glibc` symbol versions, Mesa/VA-API driver boundaries, and plugin-scanner/registry edge cases break easily across older and newer Linux distributions.

### Recommendations

- **First choice for cross-distro desktop distribution**: Use **Flatpak** (`org.gnome.Platform` + `org.freedesktop.Platform.ffmpeg-full`, see [Section 1](#1-flatpak-recommended-for-cross-distro-apps)), which provides a maintained, sandboxed GStreamer + GPU runtime across every major Linux distribution.
- **If a self-contained AppImage with bundled codecs is a hard requirement**: Consider [`video_player_media_kit`](https://pub.dev/packages/video_player_media_kit) / `media_kit`, which is designed around shipping self-contained `libmpv` + FFmpeg binaries.

---

## 9. Headless CI, Containers & Software Fallback

When running automated tests or deploying in containers/VMs without GPU acceleration or an audio server:

- Set `VIDEO_PLAYER_LINUX_RENDERER=software` to bypass OpenGL texture sharing and force `FlPixelBufferTexture` CPU rendering immediately.
- If no PipeWire/PulseAudio/ALSA audio device is available, `video_player_linux` automatically routes audio to GStreamer's `fakesink` so video playback still succeeds.
- Wrap Flutter Linux test runs with `xvfb-run -a -s "-screen 0 1280x720x24"`.
