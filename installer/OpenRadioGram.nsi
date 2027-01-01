; OpenRadioGram Windows installer (NSIS 3). Build it with installer/build.sh.
;
; Installs for the current user only, with no administrator rights: the program keeps its data
; file (arrl_radiograms.db) beside itself, so its folder must be writable. For the same reason
; neither the installer nor the uninstaller ever touches any file it did not install.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"
!include "x64.nsh"

; VERSION, PAYLOAD (folder with OpenRadioGram.exe and LICENSE.txt), SOURCE and OUTFILE come from build.sh
!define APP "OpenRadioGram"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP}"
!define APP_KEY "Software\AD8MP\${APP}"

Name "${APP}"
Caption "${APP} ${VERSION} Setup"
OutFile "${OUTFILE}"
BrandingText "${APP} ${VERSION} - AD8MP"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${APP} Setup"
VIAddVersionKey "LegalCopyright" "Copyright (C) 2026 AD8MP. GNU GPL v3."

!define MUI_ICON "${SOURCE}/resources/AD8MPSmall.ico"
!define MUI_UNICON "${SOURCE}/resources/AD8MPSmall.ico"
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TEXT "This will install ${APP} ${VERSION} on your computer.$\r$\n$\r$\nClose ${APP} first if it is open.$\r$\n$\r$\nUpdating? Your messages are kept. They are never changed or removed by this installer."
!insertmacro MUI_PAGE_WELCOME

!define MUI_DIRECTORYPAGE_TEXT_TOP "Your messages are kept in this folder too, in arrl_radiograms.db.$\r$\n$\r$\nAlready using ${APP}? Choose the folder it is in now, so it finds your messages. Otherwise keep the folder shown. Program Files can't be used."
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE CheckFolder
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP}.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Run ${APP} now"
!insertmacro MUI_PAGE_FINISH

!define MUI_UNCONFIRMPAGE_TEXT_TOP "This removes the program and its shortcuts. Your messages (arrl_radiograms.db), PDFs, backups and settings are kept."
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; Wait until OpenRadioGram.exe can be replaced (Windows locks a running program).
!macro WaitUntilClosed
  ${DoWhile} ${FileExists} "$INSTDIR\${APP}.exe"
    ClearErrors
    FileOpen $0 "$INSTDIR\${APP}.exe" a
    ${IfNot} ${Errors}
      FileClose $0
      ${ExitDo}
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${APP} is open. Close it, then choose Retry." /SD IDCANCEL IDRETRY +3
    SetErrorLevel 2
    Abort "${APP} is open."
  ${Loop}
!macroend

; $1 = why the folder can't be used, empty when it can
Function FolderProblem
  StrCpy $1 ""
  ${For} $2 1 2
    ${If} $2 = 1
      StrCpy $3 "$PROGRAMFILES32"
    ${Else}
      StrCpy $3 "$PROGRAMFILES64"
    ${EndIf}
    StrLen $4 "$3\"
    StrCpy $5 "$INSTDIR\" $4
    ${If} $5 == "$3\"
      StrCpy $1 "${APP} keeps your messages in its own folder, and Windows does not let programs save in Program Files. Choose another folder."
      Return
    ${EndIf}
  ${Next}
  CreateDirectory "$INSTDIR"
  ClearErrors
  GetTempFileName $2 "$INSTDIR"
  ${If} ${Errors}
    StrCpy $1 "${APP} can't save files in this folder. Choose another folder."
  ${Else}
    Delete "$2"
  ${EndIf}
  RMDir "$INSTDIR" ; only goes if it is empty; made again when installing
FunctionEnd

Function CheckFolder
  Call FolderProblem
  ${If} $1 != ""
    MessageBox MB_OK|MB_ICONEXCLAMATION "$1"
    Abort
  ${EndIf}
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "${APP} needs 64-bit Windows 10 or 11." /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
  ; The folder: /D=..., else where it was installed before, else the usual per-user place.
  ; (No InstallDir line: with one, Browse adds "\OpenRadioGram" to the folder picked.)
  ${If} $INSTDIR == ""
    ReadRegStr $INSTDIR HKCU "${APP_KEY}" "InstallDir"
  ${EndIf}
  ${If} $INSTDIR == ""
    StrCpy $INSTDIR "$LOCALAPPDATA\Programs\${APP}"
  ${EndIf}
  ${If} ${Silent}
    Call FolderProblem
    ${If} $1 != ""
      SetErrorLevel 4
      Quit
    ${EndIf}
  ${EndIf}
FunctionEnd

Section "${APP}" SecMain
  SectionIn RO
  !insertmacro WaitUntilClosed
  SetOutPath "$INSTDIR"
  File "${PAYLOAD}/${APP}.exe"
  File "${PAYLOAD}/LICENSE.txt"
  File "${SOURCE}/installer/README.txt"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  CreateDirectory "$SMPROGRAMS\${APP}"
  CreateShortcut "$SMPROGRAMS\${APP}\${APP}.lnk" "$INSTDIR\${APP}.exe"
  CreateShortcut "$SMPROGRAMS\${APP}\${APP} folder.lnk" "$INSTDIR"

  WriteRegStr HKCU "${APP_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "AD8MP"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${APP}.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "URLInfoAbout" "https://github.com/AD8MP/OpenRadioGram"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
  SectionGetSize ${SecMain} $0
  WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" $0
SectionEnd

Section "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\${APP}.exe"
SectionEnd

Section "Uninstall"
  !insertmacro WaitUntilClosed
  ; Only the files installed above. Never a recursive delete: messages and PDFs live here too.
  Delete "$INSTDIR\${APP}.exe"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR" ; only goes if it is empty
  Delete "$SMPROGRAMS\${APP}\${APP}.lnk"
  Delete "$SMPROGRAMS\${APP}\${APP} folder.lnk"
  RMDir "$SMPROGRAMS\${APP}"
  Delete "$DESKTOP\${APP}.lnk"
  DeleteRegKey HKCU "${UNINST_KEY}"
  ; "InstallDir" stays while messages do, so installing again finds them.
  ${IfNot} ${FileExists} "$INSTDIR\arrl_radiograms.db"
    DeleteRegKey HKCU "${APP_KEY}"
    DeleteRegKey /ifempty HKCU "Software\AD8MP"
  ${EndIf}
SectionEnd
