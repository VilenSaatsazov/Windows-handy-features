; Per-user installer. No administrator rights are required.
; Usage: makensis -DVERSION=x.y.z installer.nsi
; /S /UPDATE is used by the program to update itself.
Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"

!define APP "Pattern Rename"
!define EXE "PatternRename.exe"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\PatternRename"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"

Name "${APP}"
OutFile "..\dist\PatternRenameSetup.exe"
InstallDir "$LOCALAPPDATA\Programs\PatternRename"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
BrandingText " "
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" ""

!define MUI_ICON "..\src\app.ico"
!define MUI_UNICON "..\src\app.ico"
!define MUI_FINISHPAGE_TITLE "${APP} is ready"
!define MUI_FINISHPAGE_TEXT "Select files in File Explorer and press Alt+F2."
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "$INSTDIR"
  ; Ask again on every pass: the program may be starting, or its file may still be locked.
  StrCpy $1 0
  ${DoWhile} ${FileExists} "$INSTDIR\${EXE}"
    ExecWait '"$INSTDIR\${EXE}" --quit'
    Delete "$INSTDIR\${EXE}"
    ${If} ${FileExists} "$INSTDIR\${EXE}"
      IntOp $1 $1 + 1
      ${If} $1 > 40
        Exec '"$INSTDIR\${EXE}"'
        SetErrorLevel 2
        Abort "Pattern Rename is in use. Close it and try again."
      ${EndIf}
      Sleep 250
    ${EndIf}
  ${Loop}
  File "..\dist\${EXE}"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${RUN_KEY}" "PatternRename" '"$INSTDIR\${EXE}"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
  SectionGetSize 0 $0
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" $0
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  ${If} ${Errors}
    Exec '"$INSTDIR\${EXE}"'
  ${Else}
    Exec '"$INSTDIR\${EXE}" --updated'
  ${EndIf}
SectionEnd

Section "Uninstall"
  ExecWait '"$INSTDIR\${EXE}" --quit'
  Delete "$INSTDIR\${EXE}"
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\update\PatternRenameSetup.exe"
  RMDir "$INSTDIR\update"
  RMDir "$INSTDIR"
  DeleteRegValue HKCU "${RUN_KEY}" "PatternRename"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
  DeleteRegKey HKCU "Software\PatternRename"
SectionEnd
