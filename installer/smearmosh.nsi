; SMEARMOSH installer (NSIS 3). Built by package_release.sh:
;   makensis -DVERSION=0.9.0 -DSRCDIR=<dist folder> -DOUTFILE=<setup.exe> installer/smearmosh.nsi
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma

!ifndef VERSION
  !define VERSION "0.9.0"
!endif
!ifndef SRCDIR
  !error "Pass -DSRCDIR=<folder with smearmosh.exe>"
!endif
!ifndef OUTFILE
  !define OUTFILE "SMEARMOSH-v${VERSION}-setup.exe"
!endif

!define APPNAME   "SMEARMOSH"
!define PUBLISHER "ScarzXV"
!define WEBSITE   "https://scarz.cc"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\SMEARMOSH"

!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"

Var IsUpdate   ; 1 when SMEARMOSH itself started this installer (/S /UPDATE)

Name "${APPNAME}"
Caption "${APPNAME} ${VERSION} Setup"
BrandingText "${APPNAME} by ${PUBLISHER}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\${APPNAME}" "InstallDir"
RequestExecutionLevel admin

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "FileDescription" "${APPNAME} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Developed by ${PUBLISHER}"

!define MUI_ICON "..\assets\smearmosh.ico"
!define MUI_UNICON "..\assets\smearmosh.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Welcome to ${APPNAME} ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "Live ASCII and dither art from your photos, videos and camera.$\r$\n$\r$\nDeveloped by ${PUBLISHER}  -  ${WEBSITE}$\r$\n$\r$\nClick Next to continue."
!define MUI_COMPONENTSPAGE_SMALLDESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\smearmosh.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch ${APPNAME}"
!define MUI_FINISHPAGE_LINK "Visit ${WEBSITE}"
!define MUI_FINISHPAGE_LINK_LOCATION "${WEBSITE}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function un.onInit
  SetRegView 64
  SetShellVarContext all
FunctionEnd

; The exe can't be replaced while SMEARMOSH is open.
!macro WaitForAppClosed
  ${If} ${FileExists} "$INSTDIR\smearmosh.exe"
    StrCpy $4 0
    retry:
    ClearErrors
    FileOpen $0 "$INSTDIR\smearmosh.exe" a
    ${If} ${Errors}
      ; during an update the app is still saving and closing: give it up to 30 s
      ${If} $4 < 60
      ${AndIf} ${Silent}
        IntOp $4 $4 + 1
        Sleep 500
        Goto retry
      ${EndIf}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${APPNAME} is running. Close it, then click Retry." IDRETRY retry
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}
!macroend

Section "${APPNAME} (required)" SecApp
  SectionIn RO
  !insertmacro WaitForAppClosed
  SetOutPath "$INSTDIR"
  File /r "${SRCDIR}\*.*"

  WriteRegStr HKLM "Software\${APPNAME}" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTKEY}" "URLInfoAbout" "${WEBSITE}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\smearmosh.exe"
  WriteRegStr HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1

  ; Start Menu
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\smearmosh.exe" "" "$INSTDIR\smearmosh.exe" 0
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\uninstall.exe"
SectionEnd

Section "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\smearmosh.exe" "" "$INSTDIR\smearmosh.exe" 0
SectionEnd

Section "Virtual camera (Windows 11)" SecVcam
  ; registers smearmosh_vcam.dll so OBS / Discord can see the SMEARMOSH camera
  ExecWait '"$INSTDIR\smearmosh.exe" --install-vcam' $0
  ${If} $0 != 0
    DetailPrint "Virtual camera setup skipped (code $0). It can be installed later from the Camera button."
  ${EndIf}
SectionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPNAME} needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  SetShellVarContext all   ; shortcuts for every user (works even if a different admin approves UAC)
  ; InstallDirRegKey reads the 32-bit registry, but the app is registered in the 64-bit one
  ReadRegStr $0 HKLM "Software\${APPNAME}" "InstallDir"
  ${If} $0 != ""
  ${AndIf} $INSTDIR == "$PROGRAMFILES64\${APPNAME}"
    StrCpy $INSTDIR $0
  ${EndIf}
  StrCpy $IsUpdate 0
  ${GetParameters} $1
  ClearErrors
  ${GetOptions} $1 "/UPDATE" $2
  ${IfNot} ${Errors}
    StrCpy $IsUpdate 1
    ; keep the choices from the first install
    SectionSetFlags ${SecDesktop} 0
    SetShellVarContext all
    ReadEnvStr $3 "ProgramData"
    ${IfNot} ${FileExists} "$3\SMEARMOSH\smearmosh_vcam.dll"
      SectionSetFlags ${SecVcam} 0
    ${EndIf}
  ${EndIf}
FunctionEnd

Function .onInstSuccess
  ; Explorer starts it as the normal user, not as administrator
  ${If} $IsUpdate == 1
    Exec '"$WINDIR\explorer.exe" "$INSTDIR\smearmosh.exe"'
  ${EndIf}
FunctionEnd

Function .onInstFailed
  ${If} $IsUpdate == 1
    MessageBox MB_OK|MB_ICONEXCLAMATION "The update could not be installed. Your old version is still there."
  ${EndIf}
FunctionEnd

LangString DESC_App ${LANG_ENGLISH} "The ${APPNAME} app."
LangString DESC_Desktop ${LANG_ENGLISH} "Put a ${APPNAME} icon on your desktop."
LangString DESC_Vcam ${LANG_ENGLISH} "Lets OBS, Discord, Zoom and browsers use ${APPNAME} as a webcam. Needs Windows 11."
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecApp} $(DESC_App)
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} $(DESC_Desktop)
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVcam} $(DESC_Vcam)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  !insertmacro WaitForAppClosed
  ExecWait '"$INSTDIR\smearmosh.exe" --uninstall-vcam'
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\*.exe"
  Delete "$INSTDIR\README.txt"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${APPNAME}\*.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  Delete "$DESKTOP\${APPNAME}.lnk"
  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\${APPNAME}"
  ; settings in %APPDATA%\SMEARMOSH and the user's exported art are left alone
SectionEnd
