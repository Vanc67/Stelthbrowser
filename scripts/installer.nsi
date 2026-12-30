Unicode true
!include "MUI2.nsh"
Name "Екатеринбург за рулём"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\EkbDrive"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 32
!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\EkbDrive.exe"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\EkbDrive"

Section
  SetOutPath "$INSTDIR"
  File /r "${APPDIR}\*.*"
  File /oname=icon.ico "${ICON}"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$DESKTOP\Екатеринбург за рулём.lnk" "$INSTDIR\EkbDrive.exe" "" "$INSTDIR\icon.ico"
  CreateShortcut "$SMPROGRAMS\Екатеринбург за рулём.lnk" "$INSTDIR\EkbDrive.exe" "" "$INSTDIR\icon.ico"
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "Екатеринбург за рулём"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\icon.ico"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
SectionEnd

Section "Uninstall"
  Delete "$DESKTOP\Екатеринбург за рулём.lnk"
  Delete "$SMPROGRAMS\Екатеринбург за рулём.lnk"
  ; удаляем только то, что установили сами
  RMDir /r "$INSTDIR\resources"
  RMDir /r "$INSTDIR\locales"
  Delete "$INSTDIR\*.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\*.pak"
  Delete "$INSTDIR\*.bin"
  Delete "$INSTDIR\*.dat"
  Delete "$INSTDIR\*.json"
  Delete "$INSTDIR\icon.ico"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\LICENSES.chromium.html"
  Delete "$INSTDIR\version"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNKEY}"
SectionEnd
