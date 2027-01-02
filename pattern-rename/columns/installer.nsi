; Trial installer of the sort column. Explorer loads it from Program Files for all users,
; so administrator rights are required.
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"

!define APP "Pattern Rename Sort Columns (trial)"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\PatternRenameSortColumns"
!define REGSVR '"$WINDIR\Sysnative\regsvr32.exe"'

Name "${APP}"
OutFile "..\dist\SortColumnsTrialSetup.exe"
InstallDir "$PROGRAMFILES64\Pattern Rename Sort Columns"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
BrandingText " "

!define MUI_ICON "..\src\app.ico"
!define MUI_UNICON "..\src\app.ico"
!define MUI_FINISHPAGE_TITLE "The columns are ready"
!define MUI_FINISHPAGE_TEXT "Sign out of Windows and sign in again. Then open a folder and choose Sort > More:$\r$\n$\r$\nName reversed$\r$\nName by block$\r$\nName reversed by block$\r$\n$\r$\nRun this installer again after installing programs that add new file types."
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; A library that Explorer has loaded cannot be deleted, but it can be moved aside.
!macro ReleaseLibrary
  ${If} ${FileExists} "$INSTDIR\SortColumns.dll"
    GetTempFileName $1 "$INSTDIR"
    Delete "$1"
    Rename "$INSTDIR\SortColumns.dll" "$1"
    Delete /REBOOTOK "$1"
  ${EndIf}
!macroend

Section "Install"
  SetRegView 64
  ${IfNot} ${RunningX64}
    SetErrorLevel 2
    Abort "This trial requires 64-bit Windows."
  ${EndIf}
  SetOutPath "$INSTDIR"
  ; Windows reads changed column descriptions only after the old ones were removed.
  ${If} ${FileExists} "$INSTDIR\SortColumns.dll"
    ExecWait '${REGSVR} /s /u "$INSTDIR\SortColumns.dll"'
  ${EndIf}
  !insertmacro ReleaseLibrary
  File "..\dist\SortColumns.dll"
  File "columns.propdesc"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  ExecWait '${REGSVR} /s /i "$INSTDIR\SortColumns.dll"' $0
  ${If} $0 <> 0
    ; Repeat with messages turned on so that the reason is visible.
    IfSilent +2
      ExecWait '${REGSVR} /i "$INSTDIR\SortColumns.dll"'
    Delete "$INSTDIR\SortColumns.dll"
    Delete "$INSTDIR\columns.propdesc"
    Delete "$INSTDIR\Uninstall.exe"
    SetOutPath "$TEMP"
    RMDir "$INSTDIR"
    SetErrorLevel 2
    Abort "Windows did not accept the column (error $0)."
  ${EndIf}
  WriteRegStr HKLM "${KEY}" "DisplayName" "${APP}"
  WriteRegStr HKLM "${KEY}" "DisplayVersion" "0.2.0"
  WriteRegStr HKLM "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegStr HKLM "${KEY}" "DisplayIcon" "$INSTDIR\Uninstall.exe"
  WriteRegDWORD HKLM "${KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetRegView 64
  ExecWait '${REGSVR} /s /u /i "$INSTDIR\SortColumns.dll"'
  !insertmacro ReleaseLibrary
  Delete "$INSTDIR\columns.propdesc"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  DeleteRegKey HKLM "${KEY}"
SectionEnd
