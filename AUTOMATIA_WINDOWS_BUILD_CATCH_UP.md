# Barony Automatia — Windows build handoff

This is a historical build handoff. The current primary branch, build matrix,
and verification snapshot are maintained in docs/BUILD.md, docs/TESTING.md,
and docs/STATUS.md.

Current verified state for another AI working on the Windows build or VR renderer. Last verified 2026-09-14.

## Verified Windows capability

- 64-bit Windows, Visual Studio 18 2026 generator, x64 Release.
- Game: `build/Release/barony.exe`.
- Editor: `build/Release/editor.exe`.
- Installer: `build/installer/Barony-Automatia-Steam-dev-windows-x64.exe`.
- Latest verified installer size: 36,022,272 bytes.
- Latest verified installer SHA-256: `8A8FCD78915D55B67557F81EA1C140C54EDB4F7E922714FC3E168676F29AC1A3`.
- Release `barony.exe` SHA-256: `047A6652F45BFEBC6BB892558633524E49105273E3930DA4D15F19B7D8FBFF65`.
- Release `editor.exe` SHA-256: `05EAD1E949782579310B41619C8C8D39BC83F45BD6E01197695D24812B6B4F92`.

The build includes the optional OpenXR PCVR renderer. It is enabled by default when the official OpenXR loader is available through vcpkg. Launch VR mode with `--vr`. The VR path currently handles single-player, non-splitscreen rendering. The Windows build/package is verified; a live headset session was not performed here. An OpenXR runtime must be installed on the player's machine.

## Experimental OpenXR VR controls

The Quest Touch devices are bridged into Barony as one SDL game controller. This lets the main menu, character creation, pause menu, and other controller-aware screens use Barony's normal controller navigation while the VR tablet can still use a laser pointer and mouse-style item dragging.

| Quest control | Gameplay | Menus and tablet |
| --- | --- | --- |
| Left stick | Move relative to HMD yaw | Navigate controller focus |
| A | Use/interact | Confirm/select |
| B | Open or close inventory | Back/cancel in the main and pause menus |
| X / Y | Contextual game action | Normal alternate menu actions |
| Right stick direction | Open the ten-slot weapon wheel; release to select/use | Reserved for the wheel |
| Right stick click | Pause | Start/menu action |
| Right trigger | Attack | Hold left mouse; supports click-dragging inventory items |
| Right grip | Grab/use nearby world targets | Right mouse |
| Left trigger / grip | Defend/context | Standard controller shoulder actions where supported |
| Left controller menu button | Alternate inventory/status toggle | Select/view action where supported |

The waist hotbar and radial weapon wheel deliberately retain the keyboard-style `1` through `9`, `0` slot labels. Their layout is independent of the global controller identity and should not be converted to Barony's face-button hotbar.

The VR Physical Controls settings include physical crouch distance and Standing eye height. Standing eye height defaults to 160 cm (eye level, not total body height); adjust it to match the player's real eye level or seated setup. Runtime logs from this controls pass identify the renderer as `openxr-controls-height-16`.

## Feature and dependency profile

- S.A.M. Framework 2.8.0: `src/sam/framework`.
- Automatia SAM adapters and runtime integration enabled.
- 15-player multiplayer enabled.
- Native OpenAL Soft enabled; FMOD disabled.
- Steamworks SDK 1.65 enabled.
- OpenXR loader enabled through `OpenXR::openxr_loader`; renderer source is under `src/vr/`.
- Patched PhysicsFS 3.2.0 is used.
- Vendored `build-deps/nativefiledialog-extended` is used on Windows.
- EOS, PlayFab, TheoraPlayer, CURL, and OPUS are disabled in this configuration.

The audited runtime DLL set is:

```text
brotlicommon.dll
brotlidec.dll
bz2.dll
fmt.dll
freetype.dll
glew32.dll
jsoncpp.dll
libpng16.dll
ogg.dll
OpenAL32.dll
openxr_loader.dll
physfs.dll
SDL2.dll
SDL2_image.dll
SDL2_net.dll
SDL2_ttf.dll
steam_api64.dll
vorbis.dll
vorbisfile.dll
z.dll
```

The package validator checks x64 PE files, dependency closure, OpenAL presence, OpenXR/JsonCpp provenance, patched PhysicsFS, DLL licenses, and absence of FMOD.

## Installer behavior

The installer is the Steam side-by-side installer. Its final game directory is computed beside the detected vanilla Steam game:

```text
<Steam library>\steamapps\common\Barony
<Steam library>\steamapps\common\Barony Automatia
```

Before copying anything into a Steam library, the embedded Unicode-aware
helper searches the running Steam executable, both registry views, Steam
uninstall metadata, standard per-user/Program Files roots, and every path in
`steamapps\libraryfolders.vdf`. If those automatic sources are unavailable,
it asks for the Steam client root and requires both `steam.exe` and
`userdata` before accepting the folder. It then finds the vanilla
`Barony\barony.exe` and:

1. Creates `Barony Automatia` beside vanilla Barony.
2. Copies vanilla assets/data recursively.
3. Excludes vanilla `*.exe`, `*.dll`, `steam_appid.txt`, and `steam_autocloud.vdf`.
4. Copies the Automatia game/editor executables and audited runtime DLLs into the separate directory.
5. Adds `Barony Automatia` as a Steam non-Steam shortcut with Automatia artwork.
6. Offers an optional separate `Barony Automatia Editor` Steam shortcut.

Vanilla Barony is never overwritten. The installer rejects a destination equal to the vanilla directory. The NSIS payload is temporarily installed under local application data, then its game runtime is copied to the separate Steam-library directory.

### Installer issue diagnosed and fixed

The reported error was:

```text
Steam's Barony installation was not found.
```

Steam writes alternate library paths in `libraryfolders.vdf` with doubled separators, for example:

```text
"path" "D:\\SteamLibrary"
```

The old NSIS parser used that escaped text literally, so a Barony installation
on another drive could not be found. Discovery now lives in
`tools/barony_automatia_steam_shortcut.cpp`, which decodes VDF escapes and
handles Unicode/custom/portable Steam roots before NSIS receives the result.

## Rebuild and validation

Use the existing configured build:

```powershell
cmake --build build --config Release --target windows-installer --parallel 1
```

Validate the staged package independently:

```powershell
py -3 tools/package_windows_release.py --validate-only --output-dir build/BaronyAutomatia-Windows-x64
```

Run the SAM integration contract test:

```powershell
ctest --test-dir build -C Release --output-on-failure -R '^sam_21_integration_contract$'
```

The test name retains `sam_21` for compatibility; the source and assertions cover SAM 2.8.0.

The 2026-09-14 controls build passed all 21 enabled CTest tests. `playable_z_runtime_characterization` remains intentionally disabled because it requires an interactive Windows runtime. Independent `--validate-only` release-package validation also passed after the installer build.

## Local release inputs

```text
vcpkg: C:\dev\vcpkg
Triplet: x64-windows
Steamworks: C:\Users\conne\Barony-----Automatia\build-deps\steamworks_sdk_165
OpenAL source: C:\dev\vcpkg\downloads\kcat-openal-soft-1.25.1.tar.gz
Patched PhysicsFS: C:\Users\conne\Barony-----Automatia\build-deps\physfs-3.2.0\physfs-release-3.2.0
VC redist: C:\Program Files\Microsoft Visual Studio\18\Community\VC\Redist\MSVC\14.51.36231\vc_redist.x64.exe
NSIS: C:\Program Files (x86)\NSIS\makensis.exe
```

The local audited asset source was the installed Steam copy at `C:\Program Files (x86)\Steam\steamapps\common\Barony`. Those assets are used to validate packaging and are not embedded in the side-by-side installer; the installer copies each user's own Barony assets at install time.

## Constraints for future changes

- Keep `BARONY_AUDIO_BACKEND=OPENAL`, `OPENAL_ENABLED=ON`, and `FMOD_ENABLED=OFF` unless runtime licensing is separately reviewed.
- Keep `BARONY_WINDOWS_STEAM_PATCH_INSTALLER=ON` and `BARONY_WINDOWS_STEAM_SIDEBYSIDE_INSTALLER=ON`.
- Keep `BARONY_WINDOWS_RELEASE_PACKAGE_TARGET=ON` for the side-by-side release installer.
- Do not bundle vanilla Barony assets, vanilla executables, or vanilla DLLs.
- Keep the Steam shortcut target pointed at the Automatia directory.
- Any VR dependency added to `barony.exe` must also be included in the audited runtime closure and package manifest.

## VR model viewer and hand-alignment authoring (2026-09-25)

The dedicated `vr-openxr-steamvr` worktree now includes an in-headset model
authoring flow under Modding / Play Modded Game. In VR, the selected mounted mod
gets a `View Model` action. Its native tablet browser stays inside that mod,
shows folders and Barony `.vox` files, supports right-thumbstick scrolling, and
does not persist absolute paths.

The selected model can be previewed at a stable viewer-space anchor or attached
to either actual OpenXR grip pose. The panel edits controller-local metres,
XYZ degrees (X then Y then Z), and uniform scale with Fine/Normal/Coarse steps.
Recenter affects only the preview anchor. Save/Discard/Cancel protects dirty
work.

Profiles are written atomically to `<mod>/vr/held_models.json`; read-only mods
use an export under `<outputdir>/vr_exports`. The saved model identity is its
portable virtual path. The existing `ItemPoses::Transform` fields and resolver
are reused: gameplay maps authored paths through the active
`models/models.txt`, so no numeric cache index is persisted. Unknown fields and
future profile names survive edits.

The runtime watches the pose configuration, authored profile, and active model
list fingerprints for hot reload. PhysicsFS currently resolves only the
highest-priority `vr/held_models.json`; separate files at that virtual path are
not merged across multiple simultaneously mounted mods.

Implementation is concentrated in `src/vr/vr_model_viewer.*` and
`src/vr/vr_model_profile.*`, with the Modding UI entry in `src/ui/MainMenu.cpp`
and tracked rendering in `src/vr/vr_hands.cpp`. Non-rendering profile and input
routing tests are registered as `vr_model_profile` and `vr_controls`. See
`helpful stuff/VR Model Viewer and Hand Alignment Guide.txt` for the complete
workflow and headset acceptance checklist. No headset acceptance should be
claimed from build/test results alone.

Validation on 2026-09-25:

- Release `barony.exe` and `editor.exe` rebuilt successfully.
- Focused VR tests: 5/5 passed.
- Full CTest: 25/25 enabled tests passed; the interactive Windows runtime test
  remains disabled.
- `sam_21_integration_contract`: 1/1 passed independently.
- `windows-installer`: succeeded and independently passed staged-package
  validation.
- Installer: `build/installer/Barony-Automatia-Steam-dev-windows-x64.exe`
  (36,120,116 bytes, SHA-256
  `68C6D9D8C41A3A04CF41B25BA27AE17B327070550E1C524CDB4CCC5E54F1C760`).
- No SteamVR headset acceptance session was run in this development
  environment; perform the guide's manual checklist before declaring the tool
  comfortable or controller alignment final.

## Supervisor catch-up archive (2026-09-25)

A source-focused supervisor handoff is generated at:

```text
build/supervisor-catch-up/Barony-Automatia-VR-Supervisor-Catch-Up-2026-09-25.zip
```

The archive contains the detailed supervisor brief, manifest, current git
status, selected source/configuration snapshots, focused VR tests, affected
documentation, artifact hashes, and a scoped tracked-change patch. It does not
contain vanilla Barony assets, user data, a second installation, or release
binaries. The snapshots are review material from an intentionally dirty
working tree; preserve the checkout and do not apply the patch blindly.

The current release installer was built and validated, but this documentation
pass did not run it. Building the installer does not update the already
installed Steam-side copy until the installer itself is executed.
