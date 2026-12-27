# The main project creates an audited, binary-only payload. The NSIS commands
# below copy game assets from the user's existing Barony install, then place
# that payload beside the copied assets as a separate non-Steam game. When the
# Automatia directory already exists, the same commands intentionally update it
# in place; they never replace the vanilla Barony directory.

if (NOT DEFINED BARONY_AUTOMATIA_SIDEBYSIDE_RUNTIME_FILES)
	message(FATAL_ERROR
		"The side-by-side installer needs BARONY_AUTOMATIA_SIDEBYSIDE_RUNTIME_FILES.")
endif()

set(_barony_side_editor_shortcut_commands "")
set(_barony_side_editor_shortcut_remove "")
set(_barony_side_editor_shortcut_cleanup [=[
StrCmp $R5 1 barony_automatia_side_editor_shortcut_cleanup_done
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --remove "$R0" "Barony Automatia Editor" "$R2\editor.exe" "$R2"' $R3
barony_automatia_side_editor_shortcut_cleanup_done:
]=])
set(_barony_side_vr_shortcut_commands [=[
ReadRegStr $R4 HKCU "Software\Automatia\Barony Steam Install" "VRShortcut"
StrCmp $R4 1 0 barony_automatia_side_vr_shortcut_skip
barony_automatia_side_vr_shortcut_attempt:
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --add "$R0" "Barony Automatia VR" "$R2\barony.exe" "$R2" "$INSTDIR\automatia_steam_artwork" "--vr"' $R3
IntCmpU $R3 0 barony_automatia_side_vr_shortcut_skip barony_automatia_side_vr_shortcut_failed barony_automatia_side_vr_shortcut_failed
barony_automatia_side_vr_shortcut_failed:
MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Steam could not add the optional VR shortcut. Steam may still be running in the background. Exit it from Steam > Exit, then choose Retry. The helper log is: $INSTDIR\barony_automatia_steam_shortcut.log" IDRETRY barony_automatia_side_vr_shortcut_attempt IDCANCEL barony_automatia_side_vr_shortcut_skip
barony_automatia_side_vr_shortcut_skip:
]=])
set(_barony_side_vr_shortcut_cleanup [=[
ReadRegStr $R6 HKCU "Software\Automatia\Barony Steam Install" "VRShortcut"
StrCmp $R6 1 barony_automatia_side_vr_shortcut_cleanup_done
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --remove "$R0" "Barony Automatia VR" "$R2\barony.exe" "$R2"' $R3
barony_automatia_side_vr_shortcut_cleanup_done:
]=])
if (EDITOR_ENABLED)
	set(_barony_side_editor_shortcut_commands [=[
StrCmp $R5 1 0 barony_automatia_side_editor_shortcut_skip
barony_automatia_side_editor_shortcut_attempt:
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --add "$R0" "Barony Automatia Editor" "$R2\editor.exe" "$R2" "$INSTDIR\automatia_steam_artwork"' $R3
IntCmpU $R3 0 barony_automatia_side_editor_shortcut_skip barony_automatia_side_editor_shortcut_failed barony_automatia_side_editor_shortcut_failed
barony_automatia_side_editor_shortcut_failed:
MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Steam could not add the optional editor shortcut. Steam may still be running in the background. Exit it from Steam > Exit, then choose Retry. The helper log is: $INSTDIR\barony_automatia_steam_shortcut.log" IDRETRY barony_automatia_side_editor_shortcut_attempt IDCANCEL barony_automatia_side_editor_shortcut_skip
barony_automatia_side_editor_shortcut_skip:
]=])
	set(_barony_side_editor_shortcut_remove [=[
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --remove "$R0" "Barony Automatia Editor" "$R2\editor.exe" "$R2"' $R3
]=])
endif()

set(_barony_side_runtime_file_arguments "")
set(_barony_side_verify_runtime_commands "")
set(_barony_side_delete_runtime_commands "")
foreach(_barony_side_runtime_file IN LISTS BARONY_AUTOMATIA_SIDEBYSIDE_RUNTIME_FILES)
	string(APPEND _barony_side_runtime_file_arguments " \"${_barony_side_runtime_file}\"")
	string(APPEND _barony_side_verify_runtime_commands
		"StrCpy $R4 \"${_barony_side_runtime_file}\"\n"
		"IfFileExists \"$R2\\${_barony_side_runtime_file}\" 0 barony_automatia_side_runtime_missing\n")
	string(APPEND _barony_side_delete_runtime_commands
		"Delete \"$R2\\${_barony_side_runtime_file}\"\n")
endforeach()

# NSIS CopyFiles starts shell copy work asynchronously.  Use robocopy instead
# so a completed process exit (and the verification below) proves every game
# runtime file has reached the separate Automatia directory.
set(_barony_side_copy_runtime_commands [=[
; /IS and /IT deliberately force the packaged runtime files through to an
; existing Automatia directory, even if timestamps happen to match an older
; installer payload. This is an in-place update, not a second installation.
ExecWait '"$SYSDIR\robocopy.exe" "$INSTDIR" "$R2"@BARONY_AUTOMATIA_RUNTIME_FILE_ARGUMENTS@ /COPY:DAT /IS /IT /R:2 /W:1' $R3
IntCmpU $R3 7 barony_automatia_side_runtime_copy_ok barony_automatia_side_runtime_copy_ok barony_automatia_side_runtime_copy_failed
barony_automatia_side_runtime_copy_failed:
MessageBox MB_OK|MB_ICONSTOP "Automatia's runtime files could not be copied to $R2 (robocopy exit code $R3). Vanilla Barony was not modified."
Abort
barony_automatia_side_runtime_copy_ok:
]=])
string(REPLACE "@BARONY_AUTOMATIA_RUNTIME_FILE_ARGUMENTS@"
	"${_barony_side_runtime_file_arguments}" _barony_side_copy_runtime_commands
	"${_barony_side_copy_runtime_commands}")

set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS [=[
; The runtime component is extracted before this core section runs, so use the
; embedded Unicode-aware helper for Steam discovery instead of duplicating a
; fragile VDF parser in NSIS. The helper checks registry, running Steam, and
; common fallback locations, then walks every library in libraryfolders.vdf.
SetRegView 64
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --locate' $R3
IntCmpU $R3 0 barony_automatia_side_helper_found barony_automatia_side_helper_failed barony_automatia_side_helper_failed
barony_automatia_side_helper_failed:
MessageBox MB_OK|MB_ICONSTOP "Steam's Barony installation could not be located. Install Barony through Steam, start Steam once, and run this installer again."
Abort
barony_automatia_side_helper_found:
SetRegView 64
ReadRegStr $R0 HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
ReadRegStr $R1 HKCU "Software\Automatia\Barony Steam Install" "VanillaInstallDir"
StrCmp $R0 "" barony_automatia_side_helper_failed
StrCmp $R1 "" barony_automatia_side_helper_failed
IfFileExists "$R1\barony.exe" 0 barony_automatia_side_helper_failed
ReadRegStr $R7 HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
StrCpy $R2 "$R1 Automatia"
StrCmp $R7 "" barony_automatia_side_default_destination
StrCmp $R7 $R1 barony_automatia_side_helper_unsafe_destination
IfFileExists "$R7\barony_automatia_install.marker" barony_automatia_side_use_recorded_destination
; Older side-by-side installs predate the marker. A recorded, non-vanilla
; destination with the game, editor, and Barony data is a recognizable legacy
; install; adopt it and write the marker after the update succeeds.
IfFileExists "$R7\barony.exe" 0 barony_automatia_side_default_destination
IfFileExists "$R7\editor.exe" 0 barony_automatia_side_default_destination
IfFileExists "$R7\data\*.*" 0 barony_automatia_side_default_destination
barony_automatia_side_use_recorded_destination:
; Prefer the recorded Automatia folder so updates keep targeting the existing
; build even if vanilla Barony later moved to another Steam library.
StrCpy $R2 "$R7"
Goto barony_automatia_side_destination_ready
barony_automatia_side_default_destination:
StrCpy $R2 "$R1 Automatia"
barony_automatia_side_destination_ready:
StrCmp $R1 $R2 barony_automatia_side_helper_unsafe_destination
IfFileExists "$R2\barony_automatia_install.marker" barony_automatia_side_existing_destination
StrCmp $R7 $R2 barony_automatia_side_existing_destination
IfFileExists "$R2\*.*" barony_automatia_side_unsafe_existing_destination barony_automatia_side_new_destination
barony_automatia_side_unsafe_existing_destination:
MessageBox MB_OK|MB_ICONSTOP "The intended Barony Automatia folder already contains files but is not marked as an Automatia installation. Rename or empty it, then run this installer again. Vanilla Barony was not modified."
Abort
barony_automatia_side_existing_destination:
MessageBox MB_OK|MB_ICONINFORMATION "An existing Barony Automatia installation was found. Its packaged executables and runtime files will be updated in place; copied assets and save data will be kept."
Goto barony_automatia_side_destination_choices
barony_automatia_side_new_destination:
MessageBox MB_OK|MB_ICONINFORMATION "Barony Automatia will be installed beside vanilla Barony."
barony_automatia_side_destination_choices:
WriteRegStr HKCU "Software\Automatia\Barony Steam Install" "SteamRoot" "$R0"
WriteRegStr HKCU "Software\Automatia\Barony Steam Install" "VanillaInstallDir" "$R1"
WriteRegStr HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir" "$R2"
MessageBox MB_OK|MB_ICONINFORMATION "Barony Automatia's game files will be installed or updated first. Close Barony and the editor before continuing. Steam can stay open; if its shortcut cannot be refreshed while it is running, the installer will offer a retry after the files are updated."
StrCpy $R5 0
MessageBox MB_YESNO|MB_ICONQUESTION "Also add Barony Automatia Editor as a separate Steam Library shortcut?" IDYES barony_automatia_side_helper_editor_shortcut_requested IDNO barony_automatia_side_helper_editor_shortcut_choice_done
barony_automatia_side_helper_editor_shortcut_requested:
StrCpy $R5 1
barony_automatia_side_helper_editor_shortcut_choice_done:
StrCpy $R4 0
MessageBox MB_YESNO|MB_ICONQUESTION "Also add Barony Automatia VR as a separate Steam Library shortcut? It uses the same installation and launches with --vr." IDYES barony_automatia_side_helper_vr_shortcut_requested IDNO barony_automatia_side_helper_vr_shortcut_choice_done
barony_automatia_side_helper_vr_shortcut_requested:
StrCpy $R4 1
barony_automatia_side_helper_vr_shortcut_choice_done:
WriteRegStr HKCU "Software\Automatia\Barony Steam Install" "VRShortcut" "$R4"
Goto barony_automatia_side_helper_destination_safe
barony_automatia_side_helper_unsafe_destination:
MessageBox MB_OK|MB_ICONSTOP "Automatia refused to install because its destination matches vanilla Barony. Vanilla Barony is never modified by this installer."
Abort
barony_automatia_side_helper_destination_safe:
Goto barony_automatia_side_preinstall_done

barony_automatia_side_preinstall_done:
]=])
string(REPLACE "\\" "\\\\" CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS}")
string(REPLACE "\"" "\\\"" CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS}")

set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [=[
SetRegView 64
ReadRegStr $R0 HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
ReadRegStr $R1 HKCU "Software\Automatia\Barony Steam Install" "VanillaInstallDir"
ReadRegStr $R2 HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
ExecWait '"$INSTDIR\automatia_prerequisites\VC_redist.x64.exe" /install /quiet /norestart' $R4
StrCmp $R4 0 barony_automatia_side_redist_ok
StrCmp $R4 1638 barony_automatia_side_redist_ok
StrCmp $R4 3010 barony_automatia_side_redist_ok
MessageBox MB_OK|MB_ICONSTOP "The Microsoft Visual C++ x64 runtime could not be installed (exit code $R4). Automatia was not installed."
Abort
barony_automatia_side_redist_ok:
IfFileExists "$R2\barony.exe" barony_automatia_side_existing_install barony_automatia_side_new_install
barony_automatia_side_existing_install:
MessageBox MB_OK|MB_ICONINFORMATION "An existing Barony Automatia installation was found. Its packaged executables and runtime files will now be updated in place; copied assets and save data will be kept."
Goto barony_automatia_side_install_copy
barony_automatia_side_new_install:
MessageBox MB_OK|MB_ICONINFORMATION "Barony Automatia will be installed beside vanilla Barony."
barony_automatia_side_install_copy:
CreateDirectory "$R2"
; Add missing or newer vanilla assets, but don't force-replace user-customized
; assets on updates. Never copy vanilla executables, DLLs, or Steam cloud data.
ExecWait '"$SYSDIR\robocopy.exe" "$R1" "$R2" /E /COPY:DAT /DCOPY:DAT /R:2 /W:1 /XF *.exe *.dll steam_appid.txt steam_autocloud.vdf' $R3
IntCmpU $R3 7 barony_automatia_side_assets_ok barony_automatia_side_assets_ok barony_automatia_side_assets_failed
barony_automatia_side_assets_failed:
MessageBox MB_OK|MB_ICONSTOP "The vanilla Barony asset copy failed. Automatia was not completed."
Abort
barony_automatia_side_assets_ok:
@BARONY_AUTOMATIA_RUNTIME_COPY_COMMANDS@
@BARONY_AUTOMATIA_RUNTIME_VERIFY_COMMANDS@
Goto barony_automatia_side_runtime_ready
barony_automatia_side_runtime_missing:
MessageBox MB_OK|MB_ICONSTOP "Automatia runtime file $R4 could not be written to $R2. Check that the Steam library folder is writable, then run this installer again."
Abort
barony_automatia_side_runtime_ready:
ExecWait '"$SYSDIR\robocopy.exe" "$INSTDIR\automatia_licenses" "$R2\automatia_licenses" /E /COPY:DAT /DCOPY:DAT /R:2 /W:1' $R4
IntCmpU $R4 7 barony_automatia_side_licenses_ok barony_automatia_side_licenses_ok barony_automatia_side_licenses_failed
barony_automatia_side_licenses_failed:
MessageBox MB_OK|MB_ICONSTOP "Automatia's license material could not be copied. Automatia was not completed."
Abort
barony_automatia_side_licenses_ok:
ExecWait '"$SYSDIR\robocopy.exe" "$INSTDIR\automatia_third_party_source" "$R2\automatia_third_party_source" /E /COPY:DAT /DCOPY:DAT /R:2 /W:1' $R4
IntCmpU $R4 7 barony_automatia_side_source_ok barony_automatia_side_source_ok barony_automatia_side_source_failed
barony_automatia_side_source_failed:
MessageBox MB_OK|MB_ICONSTOP "Automatia's corresponding source material could not be copied. Automatia was not completed."
Abort
barony_automatia_side_source_ok:
FileOpen $0 "$R2\barony_automatia_install.marker" w
FileWrite $0 "Barony Automatia side-by-side installer update completed.$\r$\n"
FileWrite $0 "The packaged runtime was copied to this directory.$\r$\n"
FileClose $0
barony_automatia_side_shortcut_attempt:
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --add "$R0" "Barony Automatia" "$R2\barony.exe" "$R2" "$INSTDIR\automatia_steam_artwork"' $R3
IntCmpU $R3 0 barony_automatia_side_shortcut_ok barony_automatia_side_shortcut_failed barony_automatia_side_shortcut_failed
barony_automatia_side_shortcut_failed:
MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Barony Automatia's game files were updated, but Steam's shortcut was not refreshed. Exit Steam completely, then choose Retry. Cancel keeps the existing shortcut unchanged. The helper log is: $INSTDIR\barony_automatia_steam_shortcut.log" IDRETRY barony_automatia_side_shortcut_attempt IDCANCEL barony_automatia_side_shortcut_ok
barony_automatia_side_shortcut_ok:
@BARONY_AUTOMATIA_EDITOR_SHORTCUT_CLEANUP@
@BARONY_AUTOMATIA_VR_SHORTCUT_CLEANUP@
@BARONY_AUTOMATIA_EDITOR_SHORTCUT_COMMANDS@
@BARONY_AUTOMATIA_VR_SHORTCUT_COMMANDS@
]=])
string(REPLACE "@BARONY_AUTOMATIA_RUNTIME_COPY_COMMANDS@"
	"${_barony_side_copy_runtime_commands}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_RUNTIME_VERIFY_COMMANDS@"
	"${_barony_side_verify_runtime_commands}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_EDITOR_SHORTCUT_COMMANDS@"
	"${_barony_side_editor_shortcut_commands}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_EDITOR_SHORTCUT_CLEANUP@"
	"${_barony_side_editor_shortcut_cleanup}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_VR_SHORTCUT_COMMANDS@"
	"${_barony_side_vr_shortcut_commands}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_VR_SHORTCUT_CLEANUP@"
	"${_barony_side_vr_shortcut_cleanup}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "\\" "\\\\" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")
string(REPLACE "\"" "\\\"" CPACK_NSIS_EXTRA_INSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_INSTALL_COMMANDS}")

set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [=[
; Always read the new 64-bit registry view first. Fall back to the 32-bit
; view for installations created by an older package, and never execute a
; Delete/RMDir command with an empty destination.
SetRegView 64
ReadRegStr $R0 HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
ReadRegStr $R2 HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
StrCmp $R2 "" barony_automatia_side_uninstall_try_32
Goto barony_automatia_side_uninstall_have_destination
barony_automatia_side_uninstall_try_32:
SetRegView 32
ReadRegStr $R0 HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
ReadRegStr $R2 HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
barony_automatia_side_uninstall_have_destination:
StrCmp $R2 "" barony_automatia_side_uninstall_cleanup_registry
IfFileExists "$R2\barony_automatia_install.marker" 0 barony_automatia_side_uninstall_cleanup_registry
IfFileExists "$INSTDIR\barony_automatia_steam_shortcut.exe" 0 barony_automatia_side_uninstall_remove_runtime
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --check-stopped' $R3
IntCmpU $R3 0 barony_automatia_side_uninstall_remove_runtime barony_automatia_side_uninstall_steam_running barony_automatia_side_uninstall_steam_running
barony_automatia_side_uninstall_steam_running:
MessageBox MB_OK|MB_ICONSTOP "Steam is still running. Exit Steam completely, then run the Automatia uninstaller again. The Automatia installation was left untouched."
Abort
barony_automatia_side_uninstall_remove_runtime:
IfFileExists "$INSTDIR\barony_automatia_steam_shortcut.exe" 0 barony_automatia_side_skip_shortcut_remove
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --remove "$R0" "Barony Automatia" "$R2\barony.exe" "$R2"' $R3
ExecWait '"$INSTDIR\barony_automatia_steam_shortcut.exe" --remove "$R0" "Barony Automatia VR" "$R2\barony.exe" "$R2"' $R3
@BARONY_AUTOMATIA_EDITOR_SHORTCUT_REMOVE@
barony_automatia_side_skip_shortcut_remove:
; Preserve copied vanilla assets and save data. Only remove Automatia runtime files.
@BARONY_AUTOMATIA_RUNTIME_DELETE_COMMANDS@
RMDir /r "$R2\automatia_licenses"
RMDir /r "$R2\automatia_third_party_source"
Delete "$R2\barony_automatia_install.marker"
barony_automatia_side_uninstall_cleanup_registry:
SetRegView 64
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "VanillaInstallDir"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "VRShortcut"
DeleteRegKey /ifempty HKCU "Software\Automatia\Barony Steam Install"
SetRegView 32
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "SteamRoot"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "VanillaInstallDir"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "AutomatiaInstallDir"
DeleteRegValue HKCU "Software\Automatia\Barony Steam Install" "VRShortcut"
DeleteRegKey /ifempty HKCU "Software\Automatia\Barony Steam Install"
SetRegView 64
]=])
string(REPLACE "@BARONY_AUTOMATIA_RUNTIME_DELETE_COMMANDS@"
	"${_barony_side_delete_runtime_commands}" CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS}")
string(REPLACE "@BARONY_AUTOMATIA_EDITOR_SHORTCUT_REMOVE@"
	"${_barony_side_editor_shortcut_remove}" CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS}")
string(REPLACE "\\" "\\\\" CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS}")
string(REPLACE "\"" "\\\"" CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
	"${CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS}")
