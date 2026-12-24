!ifndef SNOW_SHOT_OWNED_CLEANUP_INCLUDED
!define SNOW_SHOT_OWNED_CLEANUP_INCLUDED
!include "${__FILEDIR__}\RunningApplication.nsh"

; Uninstall removes the auto-start Run entry before CPack deletes installed files.
!macro SnowShotUninstallOwnedCleanup
  Push "$INSTDIR"
  Call un.SnowShotEnsureInstallationClosed
!if "${SNOW_SHOT_INSTALLER_EXECUTABLE}" == "snow_shot_mini"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SnowShotMini"
!else
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SnowShot"
!endif
!macroend
!endif
