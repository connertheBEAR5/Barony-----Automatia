# Build guide

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Verified Windows profile

The current gate was built on Windows x64 with Visual Studio 18 2026, vcpkg,
OpenAL, S.A.M., 15-player mode, OpenXR available, and Steamworks disabled:

```powershell
cmake -S . -B build-codex-master `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON `
  -DBARONY_AUDIO_BACKEND=OPENAL -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-codex-master --config Release --parallel 6
ctest --test-dir build-codex-master -C Release --output-on-failure
```

The current executable is `build-codex-master/Release/barony.exe`; tests are
in the same configuration directory. A legal Barony data directory is needed
for graphical play. Headless runner commands use
`build/BaronyAutomatia-Windows-x64` as the data directory in this checkout.

## Configuration rules

Use a new build directory when changing any of these configuration boundaries:

- `BARONY_SUPER_MULTIPLAYER=ON` enables 15 slots; without it the legacy build
  has four slots.
- `AUTOMATIA_OPENXR=ON` is effective only on Windows when the official OpenXR
  loader is found. Use `OFF` for a desktop-only build.
- `STEAMWORKS=ON` requires a supplied Steamworks SDK and stages the matching
  runtime DLLs. This is a compile/runtime capability, not live Steam proof.
- `SAM_FRAMEWORK_ENABLED=ON` enables the S.A.M. runtime and its contract tests.
- `BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=ON` opts into the display/audio
  dependent Playable-Z runtime test; it is intentionally off by default.

Do not reuse one generated build directory across Steam/non-Steam or OpenXR
variants because generated configuration and staged dependencies are private
to the build.

## Tests and runner

```powershell
python tools/automatia_test.py self-test --repo-root .
python tools/automatia_test.py list --repo-root . `
  --build-dir build-codex-master --config Release
python tools/automatia_test.py suite regression `
  --build-dir build-codex-master --config Release
```

See [TESTING.md](TESTING.md) for the complete suite list and status classes.

## Steamworks build

Set the SDK root using the project’s supported CMake discovery or environment
configuration, configure a separate build with `-DSTEAMWORKS=ON`, and build the
same targets. Do not put credentials in CMake, scripts, or artifacts. The
Steam-specific smoke suite may report `REQUIREMENT_NOT_AVAILABLE` when Steam is
not logged in; that is an environment result, not a build failure.

## Linux and packaging

The repository contains broader CMake and packaging paths, but this final gate
did not run a Linux build or a packaged installer acceptance. Treat those
paths as available source configuration, not current live verification.
