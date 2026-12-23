# Contributing to `video_player_linux`

Thank you for your interest in contributing to `video_player_linux`! This guide covers our development workflow, testing standards, commit conventions, and pull request checklist.

Please read our [Code of Conduct](CODE_OF_CONDUCT.md) before participating.

---

## Experimental Status, Automated Maintenance & Licensing

This is a personal, experimental open-source project built and maintained on a **best-effort basis** with the help of **Gemini models**, and **comes with no guarantees or warranties**.

Pull requests and contributions may be accepted on a **best-effort basis**. Maintenance, pull request reviews, testing, and issue triage are **automated with the help of Gemini models**.

- **No corporate CLA required:** This is a personal open-source repository (`https://github.com/CarlosMendonca/Flutter-VPL`) and does not require a corporate Contributor License Agreement.
- **BSD-3-Clause contributions:** By submitting a pull request to this personal open-source project, you agree that your contributions are licensed under the project's [BSD 3-Clause License](LICENSE) (`SPDX-License-Identifier: BSD-3-Clause`).

---

## Prerequisites

> **Latest-only Linux target policy:** CI and maintenance target the latest stable and rolling Linux distributions (`ubuntu-latest`, `debian:stable-slim`, `fedora:latest`, `archlinux:latest`, and rolling Nix `flake.nix` / `devenv.nix`) via [`.github/workflows/ci.yml`](.github/workflows/ci.yml) and [`.github/workflows/distro-matrix.yml`](.github/workflows/distro-matrix.yml). Older/legacy LTS compatibility is not guaranteed or CI-tested; see the [Support Policy & CI Matrix](README.md#support-policy--ci-matrix).

- **Toolchain managers (optional, recommended)**:
  - **`mise`**: Uses [`mise.toml`](mise.toml) — run Dart/Flutter commands via `mise exec -- <command>`.
  - **NixOS (without `devenv`)**: Run `nix develop` (uses [`flake.nix`](flake.nix)).
  - **NixOS (with `devenv`)**: Run `devenv shell` (uses [`devenv.nix`](devenv.nix) and [`devenv.yaml`](devenv.yaml)).
- **Flutter SDK**: `>= 3.38.0` (Dart `^3.10.0`)
- **C++17 Toolchain**: `cmake`, `ninja`, `clang++` or `g++`, `pkg-config`
- **GStreamer development headers**:
  - Ubuntu/Debian:
    ```bash
    sudo apt-get install -y \
      libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
      gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
      gstreamer1.0-gl gstreamer1.0-libav gstreamer1.0-tools \
      libgtk-3-dev libgtest-dev libgmock-dev xvfb
    ```
  - Fedora / Arch Linux: see the [README](README.md#system-dependencies-build--runtime).
  - Gentoo Linux:
    ```bash
    sudo emerge --ask --noreplace \
      dev-build/cmake dev-build/ninja dev-util/pkgconf \
      x11-libs/gtk+:3 media-libs/libepoxy \
      media-libs/gstreamer media-libs/gst-plugins-base \
      media-libs/gst-plugins-good media-libs/gst-plugins-bad \
      media-libs/gst-plugins-ugly media-plugins/gst-plugins-libav \
      media-plugins/gst-plugins-vaapi media-plugins/gst-plugins-soup \
      dev-cpp/gtest x11-base/xorg-server
    ```
    Enable `opengl`, `egl`, `wayland`, and/or `X` on `media-libs/gst-plugins-base` for Tier 1 GL testing and `xvfb` on `x11-base/xorg-server` for headless integration tests (see [Gentoo packaging details](doc/packaging.md#7-gentoo-linux-first-class)).
  - NixOS (without `devenv`):
    ```bash
    nix develop
    ```
    Uses [`flake.nix`](flake.nix) (`pkgs.mkShell`) with Flutter, Clang, CMake, Ninja, `pkg-config`, GTK 3, `libepoxy`, GoogleTest, `xvfb-run`, `gst_all_1.*`, and `GST_PLUGIN_SYSTEM_PATH_1_0` configured automatically.
  - NixOS (with `devenv`):
    ```bash
    devenv shell
    ```
    Uses [`devenv.nix`](devenv.nix) and [`devenv.yaml`](devenv.yaml) with explicit `PKG_CONFIG_PATH`, `GST_PLUGIN_SYSTEM_PATH_1_0`, and `LD_LIBRARY_PATH` plus convenience scripts (`test-dart`, `test-native`, and `test-example`). See [NixOS packaging details](doc/packaging.md#6-nixos-first-class).
- **`pana`** (for pub.dev score verification):
  ```bash
  dart pub global activate pana
  ```

---

## Test-Driven Development (TDD) Workflow

We follow a strict **Red -> Green -> Refactor** workflow for both Dart and C++ changes:

1. **Red**: Write a focused unit test (or widget/integration test) demonstrating the bug or new behavior and verify that it fails for the expected reason.
2. **Green**: Implement the minimal, clean fix or feature to make the test pass.
3. **Refactor**: Clean up duplication, tighten types/bounds checks, and ensure all formatting, lints, sanitizers, and existing tests remain green.

---

## Commit Conventions & Semantic Versioning

We follow [Conventional Commits 1.0.0](https://www.conventionalcommits.org/) and [Semantic Versioning (SemVer)](https://semver.org/):

```text
<type>(<scope>): <concise imperative summary>
```

Common types and scopes:
- `feat(dart):`, `feat(native):`, `feat(protocol):` — new functionality (minor bump; patch/minor in `0.x`)
- `fix(dart):`, `fix(native):`, `fix(example):` — bug fixes (patch bump)
- `test(dart):`, `test(native):`, `test(example):` — tests and fixtures
- `docs:`, `docs(packaging):` — documentation and README updates
- `ci:`, `chore:` — workflows, Dependabot, build configuration
- `refactor(native):`, `perf(native):` — internal refactors and optimizations

Breaking changes must use `!` (e.g., `feat(protocol)!: ...`) and include a `BREAKING CHANGE:` footer. Every user-visible change must also update [`CHANGELOG.md`](CHANGELOG.md).

---

## Code Style & Licensing

- **License headers**: Every new Dart and C/C++ source file must begin with the SPDX BSD 3-Clause header:
  ```dart
  // Copyright 2026 Carlos Mendonça
  // SPDX-License-Identifier: BSD-3-Clause
  ```
  For CMake, YAML, Nix, and shell files, use `#` comments:
  ```yaml
  # Copyright 2026 Carlos Mendonça
  # SPDX-License-Identifier: BSD-3-Clause
  ```
- **Dart**: Follows [`analysis_options.yaml`](analysis_options.yaml) (`strict-casts`, `strict-inference`, `strict-raw-types`, `public_member_api_docs`, and `flutter_lints`). All public symbols must have DartDoc comments.
- **C++17**: Follows clean, consistent C++17 style. All native targets must compile cleanly under `-Wall -Wextra -Werror -Wformat=2 -Wformat-security`.

---

## Local Verification Commands

Run all relevant checks before opening a pull request. If you manage Flutter/Dart via `mise`, prefix Dart/Flutter commands with `mise exec --` (or run directly inside `nix develop` / `devenv shell`):

### 1. Dart Formatting, Static Analysis, Hygiene & Unit Tests

```bash
flutter pub get
dart format --output=none --set-exit-if-changed lib test tool
dart analyze --fatal-infos --fatal-warnings lib test tool
dart run tool/verify_hygiene.dart
flutter test --coverage
```

### 2. Example App Checks

```bash
cd example
flutter pub get
dart format --output=none --set-exit-if-changed .
dart analyze --fatal-infos --fatal-warnings
flutter test
cd ..
```

### 3. pub.dev Score & Publishing Dry Run

```bash
pana --no-warning
dart pub publish --dry-run
```

### 4. Native C++ Unit Tests with ASan & UBSan

Build native tests in an out-of-tree directory (such as `/tmp/video_player_linux_native_build`) so build artifacts never pollute the repository working tree:

```bash
cmake -S linux/test -B /tmp/video_player_linux_native_build \
  -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DVIDEO_PLAYER_LINUX_ENABLE_SANITIZERS=ON
cmake --build /tmp/video_player_linux_native_build
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
ctest --test-dir /tmp/video_player_linux_native_build --output-on-failure
```

### 5. Linux Example Build & Headless Integration Tests

```bash
cd example
flutter build linux --debug

# Default (auto GL -> software fallback) under Xvfb
xvfb-run -a -s "-screen 0 1280x720x24" \
  flutter test integration_test/video_player_test.dart -d linux

# Forced software pixel-buffer fallback under Xvfb
VIDEO_PLAYER_LINUX_RENDERER=software \
  xvfb-run -a -s "-screen 0 1280x720x24" \
  flutter test integration_test/video_player_test.dart -d linux
cd ..
```

---

## Pull Request Checklist

- [ ] Tests were written first (TDD) and cover normal paths, edge cases, and error handling.
- [ ] `dart format --output=none --set-exit-if-changed lib test tool` (root) and `dart format --output=none --set-exit-if-changed .` (`example/`) pass.
- [ ] `dart analyze --fatal-infos --fatal-warnings lib test tool` (root) and `dart analyze --fatal-infos --fatal-warnings` (`example/`) pass with zero issues.
- [ ] `dart run tool/verify_hygiene.dart` passes with zero license-header or repository hygiene errors.
- [ ] `flutter test` passes in both root and `example/`.
- [ ] Native C++ tests pass with `-DVIDEO_PLAYER_LINUX_ENABLE_SANITIZERS=ON` (ASan + UBSan) when modifying `linux/`.
- [ ] `pana` and `dart pub publish --dry-run` report no new warnings or errors.
- [ ] `Copyright 2026 Carlos Mendonça` / `SPDX-License-Identifier: BSD-3-Clause` headers and DartDoc comments are present on all new source files and public APIs.
- [ ] Documentation (`README.md`, `doc/`, `CHANGELOG.md`, `THIRD_PARTY_NOTICES.md`) is updated if behavior, dependencies, or public APIs changed.
- [ ] Commits follow Conventional Commits and are clean and atomic.

---

## Releasing & Automated Publishing (pub.dev OIDC)

Releases are published automatically to pub.dev via [`.github/workflows/publish.yml`](.github/workflows/publish.yml) using GitHub Actions OpenID Connect (OIDC) — no long-lived pub.dev credentials are stored in GitHub Secrets. Because the workflow uses `subosito/flutter-action` (which, unlike `dart-lang/setup-dart`, does not mint GitHub OIDC tokens automatically), the `publish` job explicitly requests a short-lived GitHub OIDC JWT for `https://pub.dev`, masks it in workflow logs, and registers it via `flutter pub token add https://pub.dev --env-var PUB_TOKEN` immediately before running `flutter pub publish --force`.

### One-Time Setup (After Publishing `0.1.0` Manually)

The initial `0.1.0` release must be published once manually (`dart pub publish`) to create the package on pub.dev. Afterward, configure OIDC automated publishing once:

1. **Create the `pub-dev` GitHub Environment**:
   - In GitHub repository **Settings -> Environments**, create an environment named `pub-dev`.
   - Enable **Required reviewers** and add the maintainer(s) for 1-click manual approval before any release publishes.
   - *(Optional, recommended)* Under **Deployment branches and tags**, select **Selected branches and tags** and add the release tag rule `v*`.
2. **Enable Automated Publishing on pub.dev**:
   - Open `https://pub.dev/packages/video_player_linux/admin`.
   - Enable **Automated publishing from GitHub Actions** with:
     - **Repository**: `CarlosMendonca/Flutter-VPL`
     - **Tag pattern**: `v{{version}}`
     - **Require GitHub Actions environment**: `pub-dev`

### Release Steps (`0.1.1+`)

1. Bump `version:` in [`pubspec.yaml`](pubspec.yaml) and add a matching top `## X.Y.Z` heading to [`CHANGELOG.md`](CHANGELOG.md).
2. Run local release checks (`dart run tool/verify_hygiene.dart --check-git`, Dart/native tests, `pana --no-warning`, and `dart pub publish --dry-run`).
3. Commit the release prep on `main` and push:
   ```bash
   git commit -m "chore(release): prepare vX.Y.Z"
   git push origin main
   ```
4. Create and push an annotated release tag:
   ```bash
   git tag -a vX.Y.Z -m "Release vX.Y.Z"
   git push origin vX.Y.Z
   ```
5. Watch the **Publish to pub.dev** workflow in GitHub Actions: once the `verify` job passes (strict SemVer tag, `pubspec.yaml`, and top `CHANGELOG.md` heading verification, Dart format/analyze/hygiene/tests, `dart pub publish --dry-run`, and C++17 ASan+UBSan native unit tests), approve the pending `pub-dev` environment deployment to mint the OIDC JWT and publish to pub.dev.
