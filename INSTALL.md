# Building Barony Automatia

The authoritative build options are in CMakeLists.txt and CMakePresets.json.
The maintained build matrix, tested commands, Linux CI profiles, and packaging
requirements are in docs/BUILD.md.

## Dependencies

The base build requires CMake, a C++17-capable compiler, SDL2, SDL2_image,
SDL2_net, SDL2_ttf, OpenGL, libpng, zlib, PhysicsFS, and RapidJSON. Package
names are platform-specific.

Audio is selected with BARONY_AUDIO_BACKEND=FMOD, OPENAL, NONE, or AUTO. The
legacy FMOD_ENABLED, OPENAL_ENABLED, and TREMOR_ENABLED switches remain for
older scripts, but new builds should select the backend explicitly.

Steamworks, EOS, PlayFab, OpenXR, and the Windows installer are optional and
require their corresponding SDKs or package dependencies. OpenXR is a Windows
game-only feature and is enabled only when the official loader is found.

## Windows

Use a fresh Visual Studio generator directory, build Release, and run CTest
from that directory. Build barony and editor together when both outputs are
needed. The current verified MSVC command is in docs/BUILD.md.

The legacy BARONY_WIN32_LIBRARIES combined-prefix layout is still understood
for older setups, but the current verification used vcpkg. BARONY_DATADIR only
sets a Visual Studio debugging working directory; it is not a substitute for
a complete runtime data installation.

## Linux and other platforms

The repository retains Unix CMake and CI scripts. The Linux Steam/FMOD CI
profile is ci/build-linux_fmod_steam.sh and expects its dependency bundle and
secret environment from CI. This machine had no installed WSL distribution,
so no Linux compile or test result is claimed here.

## Packaging

Windows packaging is opt-in. BARONY_WINDOWS_INSTALLER enables the CPack/NSIS
path. BARONY_WINDOWS_RELEASE_PACKAGE_TARGET enables audited staging and
requires explicit asset, vcpkg, OpenAL source, PhysicsFS source, VC
redistributable, and SDK inputs. The Steam side-by-side installer is designed
to leave vanilla Barony read-only; in-place patching is rejected when
side-by-side mode is disabled.

Use docs/BUILD.md before packaging or distributing a build.
