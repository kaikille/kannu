; Kannu's test version for Windows, before the Store: one file that installs the app for the
; Windows user who runs it. build-installer.sh gives VERSION, BUILT, BUILD, SOURCE, SIZE_KB, INPUT
; and OUTPUT, and writes the two lists of files that are included below.
;
; The program is the folder "app" in %LOCALAPPDATA%\Programs\Kannu, which holds its own uninstaller.
; An update is unpacked beside it as "new-..." and takes its place by two renames, and the folder
; it replaced goes as "old-...".
Unicode true
; Not /SOLID, which would unpack everything into a temporary file first.
SetCompressor bzip2
ManifestDPIAware true
ManifestSupportedOS all
RequestExecutionLevel user
AllowSkipFiles off

!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!include FileFunc.nsh

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\KannuTest"
!define HOME "$LOCALAPPDATA\Programs\Kannu"
!define PROGRAM "$INSTDIR\Kannu.exe"
!define SHORTCUT "$SMPROGRAMS\Kannu.lnk"

Var Target ; the folder being unpacked, until it is whole
Var MadeHome ; 1 when this setup made Kannu's folder
Var Stuck ; a file that a removal could not delete
Var AppsPage ; what Windows calls the settings page that removes programs

Name "Kannu test version"
OutFile "${OUTPUT}"
BrandingText " "
ShowInstDetails nevershow
ShowUninstDetails nevershow

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Kannu"
VIAddVersionKey "FileDescription" "Kannu test version, setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}, built ${BUILT}, ${SOURCE}"
VIAddVersionKey "LegalCopyright" "AGPL-3.0-or-later with exceptions for app stores and Microsoft's libraries"

!define MUI_ICON "${INPUT}/kannu.ico"
!define MUI_UNICON "${INPUT}/kannu.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${INPUT}/side.bmp"
!define MUI_ABORTWARNING

!define MUI_PAGE_HEADER_TEXT "Install Kannu"
!define MUI_PAGE_HEADER_SUBTEXT "Test version ${VERSION}, built ${BUILT}, ${SOURCE}"
!define MUI_LICENSEPAGE_TEXT_TOP "What this is and the terms of its parts:"
!define MUI_LICENSEPAGE_TEXT_BOTTOM "Agree installs Kannu for you alone on this PC."
!define MUI_LICENSEPAGE_BUTTON "&Agree"
!insertmacro MUI_PAGE_LICENSE "${INPUT}/terms.txt"
!define MUI_INSTFILESPAGE_ABORTHEADER_TEXT "Kannu was not installed"
!define MUI_INSTFILESPAGE_ABORTHEADER_SUBTEXT "If Kannu was on this PC already, it is still here as it was."
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "Kannu is installed"
!define MUI_FINISHPAGE_TEXT "Kannu is in the Start menu. To remove it, open Settings, then Apps, then $AppsPage."
!define MUI_FINISHPAGE_RUN "${PROGRAM}"
!define MUI_FINISHPAGE_RUN_TEXT "Start Kannu"
!insertmacro MUI_PAGE_FINISH

!define MUI_UNCONFIRMPAGE_TEXT_TOP "This removes the Kannu test version. Your account, its secret key and your messages stay on this PC, for the next time you install it. To delete them too, choose Cancel and sign out in Kannu first."
!insertmacro MUI_UNPAGE_CONFIRM
!define /redef MUI_INSTFILESPAGE_ABORTHEADER_TEXT "Kannu was not removed"
!define /redef MUI_INSTFILESPAGE_ABORTHEADER_SUBTEXT "Remove it again from the same place in Windows' settings."
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

!macro DELETE_FILE path
  ClearErrors
  Delete "${path}"
  ${If} ${Errors}
    StrCpy $Stuck "${path}"
  ${EndIf}
!macroend

!macro SHARED_FUNCTIONS un
; One setup or removal at a time, for as long as this program runs.
Function ${un}BeAlone
  System::Call 'kernel32::CreateMutexW(p 0, i 0, w "app.kannu.setup") p .r0 ?e'
  Pop $0
  ${If} $0 = 183 ; ERROR_ALREADY_EXISTS
    MessageBox MB_OK|MB_ICONINFORMATION "Kannu is already being installed or removed in another window. Finish that first." /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
FunctionEnd

; Asks an open Kannu to close, as its window's own close button does, and never ends it.
Function ${un}IsKannuOpen ; pushes 1 or 0
  Push $0
  StrCpy $0 0
  IfFileExists "${PROGRAM}" 0 done
  ClearErrors
  FileOpen $0 "${PROGRAM}" a
  IfErrors 0 +3
  StrCpy $0 1
  Goto done
  FileClose $0
  StrCpy $0 0
  done:
  Exch $0
FunctionEnd

; A file's path with every link in it followed, so that two paths of one file are the same.
Function ${un}ResolvedPath ; a path on the stack, which it takes the place of
  Exch $0
  Push $1
  System::Call 'kernel32::CreateFileW(w r0, i 0, i 7, p 0, i 3, i 0, p 0) p .r1'
  System::Call 'kernel32::GetFinalPathNameByHandleW(p r1, w .r0, i ${NSIS_MAX_STRLEN}, i 0)'
  System::Call 'kernel32::CloseHandle(p r1)'
  Pop $1
  Exch $0
FunctionEnd

Function ${un}AskKannuToClose
  Push $0
  Push $1
  Push $2
  Push $3
  Push $4
  Push "${PROGRAM}"
  Call ${un}ResolvedPath
  Pop $4
  StrCpy $0 0
  next:
  FindWindow $0 "WinUIDesktopWin32WindowClass" "" 0 $0
  IntCmp $0 0 done
  ; windowMark in app/window.cpp.
  System::Call 'user32::GetPropW(p r0, w "app.kannu.window") p .r1'
  IntCmp $1 0 next
  System::Call 'user32::GetWindowThreadProcessId(p r0, *i .r1)'
  System::Call 'kernel32::OpenProcess(i 0x1000, i 0, i r1) p .r2'
  IntCmp $2 0 next
  System::Call 'kernel32::QueryFullProcessImageNameW(p r2, i 0, w .r3, *i ${NSIS_MAX_STRLEN})'
  System::Call 'kernel32::CloseHandle(p r2)'
  Push $3
  Call ${un}ResolvedPath
  Pop $3
  StrCmp $3 $4 0 next
  System::Call 'user32::PostMessageW(p r0, i 0x10, p 0, p 0)'
  Goto next
  done:
  Pop $4
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

Function ${un}CloseKannu ; pushes 1 once Kannu is closed, 0 if the person says no
  Push $0
  Push $1
  Call ${un}IsKannuOpen
  Pop $0
  StrCmp $0 0 closed
  MessageBox MB_OKCANCEL|MB_ICONINFORMATION "Kannu is open. Choose OK to close it. If you are in a room, you leave it." /SD IDCANCEL IDCANCEL refused
  ask:
  DetailPrint "Kannu is closing..."
  Call ${un}AskKannuToClose
  StrCpy $1 0
  wait:
  Sleep 250
  Call ${un}IsKannuOpen
  Pop $0
  StrCmp $0 0 closed
  IntOp $1 $1 + 1
  ; 30 seconds, longer than leaveTimeout in app/window.cpp, for which Kannu may leave a room.
  IntCmp $1 120 0 wait
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Kannu has not closed yet. If it is signing you out, it closes once that is done. Choose Retry to ask it again." /SD IDCANCEL IDRETRY ask
  refused:
  StrCpy $0 0
  Goto end
  closed:
  StrCpy $0 1
  end:
  Pop $1
  Exch $0
FunctionEnd

; Takes a version's folder away by its own uninstaller, which deletes the files it lists.
Function ${un}DropVersion ; its folder on the stack
  Exch $0
  Push $1
  ${If} ${FileExists} "$0\uninstall.exe"
    ExecWait '"$0\uninstall.exe" /S /UPDATE _?=$0' $1
    Delete "$0\uninstall.exe"
  ${EndIf}
  RMDir "$0"
  Pop $1
  Pop $0
FunctionEnd

; What a setup that was cut short left.
Function ${un}DropLeftovers
  Push $0
  Push $1
  Push $2
  StrCpy $2 "new-"
  kind:
  FindFirst $0 $1 "${HOME}\$2*"
  ${While} $1 != ""
    Push "${HOME}\$1"
    Call ${un}DropVersion
    FindNext $0 $1
  ${EndWhile}
  FindClose $0
  ${If} $2 == "new-"
    StrCpy $2 "old-"
    Goto kind
  ${EndIf}
  Pop $2
  Pop $1
  Pop $0
FunctionEnd
!macroend
!insertmacro SHARED_FUNCTIONS ""
!insertmacro SHARED_FUNCTIONS "un."

; Renames a folder, which Windows refuses while a program has a file in it open. A virus scanner
; does so for a moment after the files are written, hence the wait.
Function RenameFolder ; from and to on the stack, pushes 1 or 0
  Exch $1
  Exch
  Exch $0
  Push $2
  StrCpy $2 0
  again:
  ClearErrors
  Rename "$0" "$1"
  IfErrors 0 renamed
  Sleep 250
  IntOp $2 $2 + 1
  IntCmp $2 20 0 again
  StrCpy $0 0
  Goto end
  renamed:
  StrCpy $0 1
  end:
  Pop $2
  Exch $0
  Exch
  Pop $1
FunctionEnd

Function CheckSpace ; pushes 1 or 0
  Push $0
  Push $1
  Push $2
  IntOp $2 ${SIZE_KB} / 1024
  IntOp $2 $2 + 20
  again:
  System::Call 'kernel32::GetDiskFreeSpaceExW(w "${HOME}", *l .r1, p 0, p 0) i .r0'
  ${If} $0 = 0
    StrCpy $0 1 ; Windows does not say, so the copy shows it
    Goto end
  ${EndIf}
  System::Int64Op $1 / 1048576
  Pop $1
  StrCpy $0 1
  IntCmp $1 $2 end 0 end
  StrCpy $0 0
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Kannu needs $2 MB of free space for its folder ${HOME}, and there is $1 MB. Make room, then choose Retry." /SD IDCANCEL IDRETRY again
  end:
  Pop $2
  Pop $1
  Exch $0
FunctionEnd

; Stops the setup with the Kannu that was there untouched.
!macro STOP reason
  Call DropTarget
  SetErrorLevel 2
  Abort "${reason}"
!macroend

Function DropTarget
  ${If} $Target != ""
    SetOutPath "${HOME}"
    Push $Target
    Call DropVersion
    ${If} $Target == $INSTDIR
    ${AndIfNot} ${FileExists} "$INSTDIR\uninstall.exe"
      DeleteRegKey HKCU "${UNINSTALL_KEY}"
    ${EndIf}
    StrCpy $Target ""
  ${EndIf}
  ${If} $MadeHome == 1
    SetOutPath "$TEMP"
    RMDir "${HOME}"
  ${EndIf}
FunctionEnd

Function .onInit
  ${If} ${IsNativeARM64}
    MessageBox MB_OK|MB_ICONSTOP "This Kannu is made for Intel and AMD processors, and this PC has an ARM processor. Nothing was installed." /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastBuild} 17763
    MessageBox MB_OK|MB_ICONSTOP "Kannu needs 64-bit Windows 10, version 1809 or later." /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
  Call BeAlone
  SetShellVarContext current
  StrCpy $INSTDIR "${HOME}\app"
  ${If} ${AtLeastBuild} 22000
    StrCpy $AppsPage "Installed apps"
  ${Else}
    StrCpy $AppsPage "Apps && features"
  ${EndIf}

  ReadRegDWORD $0 HKCU "${UNINSTALL_KEY}" "Build"
  ${If} $0 > ${BUILD}
    ReadRegStr $1 HKCU "${UNINSTALL_KEY}" "DisplayVersion"
    MessageBox MB_OK|MB_ICONINFORMATION "The Kannu on this PC is newer than the one in this file, so nothing was changed.$\n$\nOn this PC: $1$\nIn this file: ${VERSION}, ${BUILT}, ${SOURCE}" /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
FunctionEnd

Function .onInstFailed
  Call DropTarget
FunctionEnd

Function WriteRegistry
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "Kannu (test version)"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}, ${BUILT}, ${SOURCE}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "${PROGRAM}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "Taitoa Kaikille ry"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/kaikille/kannu"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "Build" ${BUILD}
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" ${SIZE_KB}
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
FunctionEnd

Section
  ; A link to a folder on another drive that a person put here stays: only a removal deletes HOME.
  ${IfNot} ${FileExists} "${HOME}\*.*"
    CreateDirectory "${HOME}"
    StrCpy $MadeHome 1
  ${EndIf}
  Call DropLeftovers
  Call CheckSpace
  Pop $0
  ${If} $0 = 0
    !insertmacro STOP "There was too little free space."
  ${EndIf}

  System::Call 'kernel32::GetTickCount() i .r9'
  ${If} ${FileExists} "$INSTDIR\*.*"
    StrCpy $Target "${HOME}\new-$9"
  ${Else}
    StrCpy $Target $INSTDIR
  ${EndIf}

  ; The uninstaller first, and on a first install its entry in Windows' settings, so that a setup
  ; that is cut short can be removed.
  ClearErrors
  CreateDirectory "$Target"
  WriteUninstaller "$Target\uninstall.exe"
  ${If} $Target == $INSTDIR
    Call WriteRegistry
  ${EndIf}
  !include "${INPUT}/install-files.nsh"
  ; This program's own folder is the one it wrote to last, and Windows renames no such folder.
  SetOutPath "${HOME}"
  ${If} ${Errors}
    !insertmacro STOP "Kannu's files could not be written to ${HOME}."
  ${EndIf}

  ${If} $Target != $INSTDIR
    Call CloseKannu
    Pop $0
    ${If} $0 = 0
      !insertmacro STOP "Kannu was open, so it was not updated."
    ${EndIf}

    swap:
    Push "$INSTDIR"
    Push "${HOME}\old-$9"
    Call RenameFolder
    Pop $0
    ${If} $0 = 0
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Another program has a file or folder open in $INSTDIR. Close that program, then choose Retry." /SD IDCANCEL IDRETRY swap
      !insertmacro STOP "Another program had a file of Kannu open."
    ${EndIf}
    Push "$Target"
    Push "$INSTDIR"
    Call RenameFolder
    Pop $0
    ${If} $0 = 0
      Push "${HOME}\old-$9"
      Push "$INSTDIR"
      Call RenameFolder
      Pop $0
      ${If} $0 = 0
        StrCpy $Target ""
        SetErrorLevel 2
        Abort "Kannu is not whole. Run this setup again to repair it."
      ${EndIf}
      !insertmacro STOP "The new Kannu could not take the place of the old one."
    ${EndIf}
    Call WriteRegistry
  ${EndIf}
  StrCpy $Target ""

  SetOutPath "$INSTDIR"
  CreateShortcut "${SHORTCUT}" "${PROGRAM}"
  SetOutPath "${HOME}"
  Call DropLeftovers
SectionEnd

Function un.onInit
  SetShellVarContext current
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  ${If} ${Errors}
    Call un.BeAlone
  ${EndIf}
FunctionEnd

Section "Uninstall"
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  ${IfNot} ${Errors}
    !include "${INPUT}/uninstall-files.nsh"
    Return
  ${EndIf}

  Call un.CloseKannu
  Pop $0
  ${If} $0 = 0
    SetErrorLevel 2
    Abort "Kannu was open, so it was not removed."
  ${EndIf}
  Delete "${SHORTCUT}"
  remove:
  StrCpy $Stuck ""
  !include "${INPUT}/uninstall-files.nsh"
  ${If} $Stuck == ""
    !insertmacro DELETE_FILE "$INSTDIR\uninstall.exe"
  ${EndIf}
  ${If} $Stuck != ""
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Another program has this file of Kannu open:$\n$Stuck$\n$\nClose that program, then choose Retry." /SD IDCANCEL IDRETRY remove
    SetErrorLevel 2
    Abort "This file is still there: $Stuck"
  ${EndIf}
  RMDir "$INSTDIR"
  Call un.DropLeftovers
  RMDir "${HOME}"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
SectionEnd
