## Summary

<!-- Briefly describe what this PR changes and why. Link any related issues (e.g., Fixes #123). -->

## Type of Change

- [ ] Bug fix (`fix:`)
- [ ] New feature (`feat:`)
- [ ] Documentation (`docs:`)
- [ ] Refactor / performance (`refactor:` / `perf:`)
- [ ] CI / tooling (`ci:` / `chore:`)

## Testing Performed

- [ ] Added or updated unit/widget/integration tests first (TDD)
- [ ] `dart format --output=none --set-exit-if-changed lib test tool` (root) and `dart format --output=none --set-exit-if-changed .` (`example/`)
- [ ] `dart analyze --fatal-infos --fatal-warnings lib test tool` (root) and `dart analyze --fatal-infos --fatal-warnings` (`example/`)
- [ ] `dart run tool/verify_hygiene.dart` passes
- [ ] `flutter test` (root & `example/`)
- [ ] Native C++ unit tests pass with `-DVIDEO_PLAYER_LINUX_ENABLE_SANITIZERS=ON` (ASan + UBSan)
- [ ] Headless Linux integration tests pass under `xvfb-run` (both `auto` and `VIDEO_PLAYER_LINUX_RENDERER=software`)
- [ ] `pana --no-warning` and `dart pub publish --dry-run` verified

## Checklist

- [ ] Commits follow [Conventional Commits](https://www.conventionalcommits.org/)
- [ ] All new source files include the `Copyright 2026 Carlos Mendonça` / `SPDX-License-Identifier: BSD-3-Clause` header
- [ ] All new public Dart APIs include DartDoc comments
- [ ] `CHANGELOG.md` and documentation (`README.md`, `doc/`, `THIRD_PARTY_NOTICES.md`) updated as appropriate
- [ ] Security boundaries (URI/asset/header validation, bounded allocations, thread marshaling) preserved
- [ ] I agree that my contributions are licensed under this repository's [BSD-3-Clause License](https://github.com/CarlosMendonca/video_player_linux/blob/main/LICENSE) (no CLA required)
