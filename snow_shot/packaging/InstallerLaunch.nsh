!ifndef SNOW_SHOT_INSTALLER_LAUNCH_INCLUDED
!define SNOW_SHOT_INSTALLER_LAUNCH_INCLUDED
!ifndef SNOW_SHOT_INSTALLER_EXECUTABLE
!define SNOW_SHOT_INSTALLER_EXECUTABLE "snow_shot"
!endif

Function SnowShotLaunchDesktop
  ClearErrors
  Exec '"$INSTDIR\bin\${SNOW_SHOT_INSTALLER_EXECUTABLE}.exe"'
  IfErrors snowDesktopFailed
  Goto snowDesktopDone
snowDesktopFailed:
  DetailPrint "$(SnowShotDesktopLaunchFailed)"
  MessageBox MB_OK|MB_ICONEXCLAMATION "$(SnowShotDesktopLaunchFailed)" /SD IDOK
snowDesktopDone:
FunctionEnd

; MUI's finish-page checkbox handles interactive launches. Silent setup has
; no finish page, and only restarts an app it closed after installation succeeds.
Function .onInstSuccess
  IfSilent 0 snowRestartDone
  StrCmp $SnowShotRestartRequired 1 0 snowRestartDone
  Call SnowShotLaunchDesktop
snowRestartDone:
FunctionEnd
!endif
