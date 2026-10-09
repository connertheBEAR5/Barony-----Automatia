# Build matrix

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## CMake profiles

| Variable | Values/meaning |
| --- | --- |
| BUILD_TESTING | Enables deterministic test executables and CTest registration. |
| BARONY_SUPER_MULTIPLAYER | ON selects 15 players; OFF keeps legacy four-player mode. |
| SAM_FRAMEWORK_ENABLED | Enables S.A.M.; default is ON. |
| AUTOMATIA_OPENXR | Requests optional Windows game OpenXR; default is ON, loader required. |
| BARONY_AUDIO_BACKEND | AUTO, FMOD, OPENAL, or NONE. |
| TREMOR_ENABLED | Uses Tremor instead of libvorbis for OpenAL where available. |
| STEAMWORKS | Enables Steamworks when STEAMWORKS_ROOT/SDK discovery succeeds. |
| EOS / PLAYFAB | Enable optional integrations and require their build environment. |
| EDITOR_ENABLED / GAME_ENABLED | Legacy target gates used by platform/CI profiles. |
| BARONY_WINDOWS_INSTALLER | Opt-in CPack/NSIS installer target. |
| BARONY_WINDOWS_RELEASE_PACKAGE_TARGET | Opt-in audited release staging with explicit inputs. |
| BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST | Opts into the interactive graphical runtime characterization test. |

Use separate build directories when changing these. Generated Config.hpp is
private to the build directory.

## Verified Windows MSVC command

The current audit used Visual Studio 18 2026, x64, vcpkg, OpenAL, S.A.M., and
15-player mode:

~~~powershell
cmake -S . -B build-windows-vr `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON -DBARONY_AUDIO_BACKEND=OPENAL `
  -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=OFF -DEOS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-windows-vr --config Release --parallel 6
ctest --test-dir build-windows-vr -C Release --output-on-failure
~~~

For desktop-only compilation use another directory with AUTOMATIA_OPENXR=OFF.

## Verified Windows Steamworks command

The current checkout contains a Steamworks SDK under build-deps for this audit;
normal developers should use their licensed SDK installation instead:

~~~powershell
$env:STEAMWORKS_ROOT = 'C:/path/to/steamworks_sdk'
cmake -S . -B build-windows-steam `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON -DBARONY_AUDIO_BACKEND=OPENAL `
  -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=ON -DEOS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-windows-steam --config Release --parallel 6
ctest --test-dir build-windows-steam -C Release --output-on-failure
~~~

This verifies compile/test integration only. It does not log into Steam, prove
ownership, or test lobbies, Workshop, achievements, DLC, or online transport.

## CMake presets and Linux CI

CMakePresets.json contains MSYS2 MinGW-w64 OpenAL/15-player profiles and
six-job build/test presets, including Steam+EOS and installer variants. The
Linux CI scripts use Unix Makefiles, GCC, FMOD, and a separately provisioned
dependency bundle. See ci/build-linux_fmod_steam.sh and
ci/build-linux_fmod_steam_eos-barony.sh. Linux was not runnable in this audit
because WSL has no installed distribution.

## Packaging and runtime data

The game and editor need Barony data directories books, data, fonts, images,
items, lang, maps, models, music, and sound at runtime. The Windows release
helper stages dependency DLLs, OpenXR/Steamworks runtime files when enabled,
the editor optionally, and the tracked VR tuning file. Do not package an
unverified or incomplete asset set.

The side-by-side Steam installer is the supported Steam integration package
shape. CMake rejects in-place patching when side-by-side mode is disabled and
requires explicit audited inputs for the release package target.
