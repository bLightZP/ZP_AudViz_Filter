Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"

!define ROOT ".."
!define PACK "${ROOT}\out\x64-release\Plugins\projectM"
!define FILTER "{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}"
!define PAGE "{78309286-3529-4658-8127-773263B316C1}"
!define UNINSTALLER "Uninstall-ZPAudViz.exe"
!define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall"

; The verification build uses disposable keys in both redirected CLSID views.
!ifdef TEST_PROFILE
  RequestExecutionLevel user
  !define HIVE HKCU
  !define CLASSES "Software\Classes\CLSID\${TEST_PROFILE}"
  !define PRODUCT "Software\ZPAudVizInstallerTests\${TEST_PROFILE}"
  OutFile "${ROOT}\out\installer-test\${TEST_PROFILE}\ZPAudViz-Test.exe"
!else
  RequestExecutionLevel admin
  !define HIVE HKLM
  !define CLASSES "Software\Classes\CLSID"
  !define PRODUCT "${ARP}\ZPAudViz"
  OutFile "${ROOT}\out\ZPAudViz-Setup.exe"
!endif

VIProductVersion "${PRODUCT_VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "ZP AudViz"
VIAddVersionKey /LANG=1033 "FileDescription" "ZP AudViz DirectShow filter installer"
VIAddVersionKey /LANG=1033 "FileVersion" "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Copyright (c) ZP AudViz contributors"
Name "ZP AudViz"
InstallDir ""
BrandingText "ZP AudViz"
SetCompressor /SOLID lzma
AllowSkipFiles off
!define MUI_LICENSEPAGE_TEXT_TOP "These licenses cover the two projectM presets included with ZP AudViz."
!define MUI_PAGE_HEADER_TEXT "Preset licenses"
!define MUI_PAGE_HEADER_SUBTEXT "Review the terms for Resonant Tide and Memories of Green."
!insertmacro MUI_PAGE_LICENSE "${ROOT}\out\installer\Preset-Licenses-UTF16.txt"
!define MUI_DIRECTORYPAGE_TEXT_TOP "Choose where to install ZP AudViz and its effects. DirectShow applications can use the registered filter from this folder."
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  SetRegView 32
  ; /D already sets $INSTDIR. Otherwise prefer our existing installation.
  ${If} $INSTDIR == ""
    ReadRegStr $INSTDIR ${HIVE} "${PRODUCT}" "InstallLocation"
    ${If} $INSTDIR == ""
      ${If} ${RunningX64}
        StrCpy $INSTDIR "$PROGRAMFILES64\ZP AudViz"
      ${Else}
        StrCpy $INSTDIR "$PROGRAMFILES\ZP AudViz"
      ${EndIf}
    ${EndIf}
  ${EndIf}
FunctionEnd

; Hash editable assets before updating or removing them. Keep the installed
; fingerprint outside the editable directory and never adopt pre-existing files.
!macro Fingerprint PREFIX
Function ${PREFIX}Fingerprint
  StrCpy $1 ""
  System::Call '* (i 20, i 0, i 0, i 0, i 0) p .r2'
  ${If} $2 != 0
    System::Call 'msi::MsiGetFileHashW(w r0, i 0, p r2) i .r3'
    ${If} $3 == 0
      System::Call '*$2(i, i .r3, i .r4, i .r5, i .r6)'
      StrCpy $1 "$3/$4/$5/$6"
    ${EndIf}
    System::Free $2
  ${EndIf}
FunctionEnd
!macroend
!insertmacro Fingerprint ""
!insertmacro Fingerprint "un."

!macro InstallFile DIR SRC NAME
  SetOutPath "$INSTDIR\${DIR}"
  File "/oname=${NAME}" "${SRC}"
!macroend
!macro RemoveFile DIR SRC NAME
  ${If} ${FileExists} "$INSTDIR\${DIR}\${NAME}"
    ClearErrors
    Delete "$INSTDIR\${DIR}\${NAME}"
    IfErrors 0 +2
      Abort "Could not remove ${NAME}. Close applications using it and retry."
  ${EndIf}
!macroend
!macro InstallSample DIR SRC NAME
  StrCpy $0 "$INSTDIR\${DIR}\${NAME}"
  StrCpy $8 1
  ${If} ${FileExists} "$0"
    Call Fingerprint
    ReadRegStr $7 ${HIVE} "${PRODUCT}\Samples" "${DIR}\${NAME}"
    ${If} $7 == ""
    ${OrIf} $7 != $1
      DetailPrint "Keeping existing ${NAME}"
      StrCpy $8 0
    ${EndIf}
  ${EndIf}
  ${If} $8 == 1
    !insertmacro InstallFile "${DIR}" "${SRC}" "${NAME}"
    Call Fingerprint
    ${If} $1 == ""
      Abort "Could not record ${NAME} for future updates."
    ${EndIf}
    ClearErrors
    WriteRegStr ${HIVE} "${PRODUCT}\Samples" "${DIR}\${NAME}" "$1"
    IfErrors 0 +2
      Abort "Could not save the installed sample information."
  ${EndIf}
!macroend
!macro RemoveSample DIR SRC NAME
  ReadRegStr $7 ${HIVE} "${PRODUCT}\Samples" "${DIR}\${NAME}"
  ${If} $7 != ""
    StrCpy $0 "$INSTDIR\${DIR}\${NAME}"
    Call un.Fingerprint
    ${If} $1 == $7
      !insertmacro RemoveFile "${DIR}" "${SRC}" "${NAME}"
    ${EndIf}
  ${EndIf}
!macroend

!macro Shader MODE NAME
  !insertmacro ${MODE}Sample "VizEffects" "${ROOT}\VizEffects\${NAME}" "${NAME}"
!macroend
!macro Notice MODE NAME
  !insertmacro ${MODE}File "Plugins\projectM\notices" "${PACK}\notices\${NAME}" "${NAME}"
!macroend
!macro PackFile MODE NAME
  !insertmacro ${MODE}File "Plugins\projectM" "${PACK}\${NAME}" "${NAME}"
!macroend

; Keep an explicit distribution list. Local experiments and third-party presets
; in a developer's runtime folders must not become release payload.
!macro Payload MODE
  !insertmacro ${MODE}File "." "${ROOT}\out\x86-release\ZPAudViz.dll" "ZPAudViz32.dll"
  !insertmacro ${MODE}File "Plugins\projectM\x86" "${ROOT}\out\x86-release\Plugins\projectM\x86\ZPAudVizProjectM.dll" "ZPAudVizProjectM.dll"
  ${If} ${RunningX64}
    !insertmacro ${MODE}File "." "${ROOT}\out\x64-release\ZPAudViz.dll" "ZPAudViz64.dll"
    !insertmacro ${MODE}File "Plugins\projectM\x64" "${PACK}\x64\ZPAudVizProjectM.dll" "ZPAudVizProjectM.dll"
  ${EndIf}
  !insertmacro Shader ${MODE} "AtlasAfterimage.hlsl"
  !insertmacro Shader ${MODE} "AuroraCathedral.hlsl"
  !insertmacro Shader ${MODE} "BasaltChoir.hlsl"
  !insertmacro Shader ${MODE} "DatamoshGarden.hlsl"
  !insertmacro Shader ${MODE} "EndlessBrocade.hlsl"
  !insertmacro Shader ${MODE} "EventHorizonChoir.hlsl"
  !insertmacro Shader ${MODE} "LiquidChrome.hlsl"
  !insertmacro Shader ${MODE} "LotusOfLight.hlsl"
  !insertmacro Shader ${MODE} "MercuryOrchard.hlsl"
  !insertmacro Shader ${MODE} "MyceliumDream.hlsl"
  !insertmacro Shader ${MODE} "OpArtOasis.hlsl"
  !insertmacro Shader ${MODE} "PhasegateTunnel.hlsl"
  !insertmacro Shader ${MODE} "SatinCyclone.hlsl"
  !insertmacro Shader ${MODE} "SolarFurnace.hlsl"
  !insertmacro Shader ${MODE} "VoltageArcade.hlsl"
  !insertmacro Shader ${MODE} "ExpansionACommon.hlsli"
  !insertmacro Shader ${MODE} "ExpansionBCommon.hlsli"
  !insertmacro Shader ${MODE} "MagicCommon.hlsli"
  !insertmacro Shader ${MODE} "NativeCommon.hlsli"
  !insertmacro Shader ${MODE} "OpticalHistory.hlsli"
  !insertmacro Shader ${MODE} "TransientMarks.hlsli"
  !insertmacro ${MODE}File "VizEffects" "${ROOT}\VizEffects\Creating effects.md" "Creating effects.md"
  !insertmacro ${MODE}File "VizEffects" "${ROOT}\VizEffects\readme.txt" "readme.txt"
  !insertmacro ${MODE}Sample "Plugins\projectM\presets" "${ROOT}\plugins\projectM\presets\Resonant Tide.milk" "Resonant Tide.milk"
  !insertmacro ${MODE}Sample "Plugins\projectM\presets" "${ROOT}\plugins\projectM\presets\Memories of Green.milk" "Memories of Green.milk"
  !insertmacro PackFile ${MODE} "LICENSE"
  !insertmacro PackFile ${MODE} "README.md"
  !insertmacro PackFile ${MODE} "projectM-source.zip"
  !insertmacro ${MODE}File "Plugins\projectM" "${ROOT}\plugins\projectM\Preset-Licenses.txt" "Preset-Licenses.txt"
  !insertmacro Notice ${MODE} "Apache-2.0.txt"
  !insertmacro Notice ${MODE} "GLEW.txt"
  !insertmacro Notice ${MODE} "GLM.txt"
  !insertmacro Notice ${MODE} "HLSLParser.txt"
  !insertmacro Notice ${MODE} "projectm-eval.md"
  !insertmacro Notice ${MODE} "projectM.txt"
  !insertmacro ${MODE}File "ZPAudViz-notices" "${ROOT}\third_party\audiofilus\Audiofilus-LICENSE.txt" "Audiofilus-LICENSE.txt"
  !insertmacro ${MODE}File "ZPAudViz-notices" "${ROOT}\third_party\directshow_baseclasses\LICENSE" "DirectShow-BaseClasses.txt"
!macroend

!macro RegisterClass CLSID MODEL BITS
  WriteRegStr ${HIVE} "${CLASSES}\${CLSID}\InprocServer32" "" "$INSTDIR\ZPAudViz${BITS}.dll"
  WriteRegStr ${HIVE} "${CLASSES}\${CLSID}\InprocServer32" "ThreadingModel" "${MODEL}"
!macroend
!macro UnregisterClass CLSID MODEL BITS
  ReadRegStr $0 ${HIVE} "${CLASSES}\${CLSID}\InprocServer32" ""
  ${If} $0 == "$INSTDIR\ZPAudViz${BITS}.dll"
    DeleteRegKey ${HIVE} "${CLASSES}\${CLSID}\InprocServer32"
    DeleteRegKey /ifempty ${HIVE} "${CLASSES}\${CLSID}"
  ${EndIf}
!macroend
!macro Classes OP BITS
  SetRegView ${BITS}
  !insertmacro ${OP}Class "${FILTER}" "Both" ${BITS}
  !insertmacro ${OP}Class "${PAGE}" "Apartment" ${BITS}
!macroend

; Detect a loaded DLL before modifying either architecture. The desktop player
; may keep it mapped even after its graph has stopped.
!macro CheckDll PATH
  StrCpy $0 "$INSTDIR\${PATH}"
  ${If} ${FileExists} "$0"
    System::Call 'kernel32::CreateFileW(w r0, i 0x40000000, i 7, p 0, i 3, i 0, p 0) p .r1'
    ${If} $1 == -1
      MessageBox MB_OK|MB_ICONSTOP "Close applications using $0 and check that the file is writable, then run setup again." /SD IDOK
      SetErrorLevel 1
      Abort
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r1)'
  ${EndIf}
!macroend
!macro CheckLibraries
  !insertmacro CheckDll "ZPAudViz32.dll"
  !insertmacro CheckDll "Plugins\projectM\x86\ZPAudVizProjectM.dll"
  ${If} ${RunningX64}
    !insertmacro CheckDll "ZPAudViz64.dll"
    !insertmacro CheckDll "Plugins\projectM\x64\ZPAudVizProjectM.dll"
  ${EndIf}
!macroend

Section "ZP AudViz"
  !ifdef TEST_PROFILE
    ${If} $INSTDIR != "$EXEDIR\install root"
      ; Let the isolated test inspect the wizard's proposed destination.
      FileOpen $0 "$EXEDIR\proposed-directory.txt" w
      FileWriteUTF16LE /BOM $0 "$INSTDIR"
      FileClose $0
      SetErrorLevel 42
      Abort "Verification builds install only inside their private test directory."
    ${EndIf}
  !endif
  SetRegView 32
  ReadRegStr $0 ${HIVE} "${PRODUCT}" "InstallLocation"
  ${If} $0 != ""
  ${AndIf} $0 != $INSTDIR
  ${AndIf} ${FileExists} "$0\${UNINSTALLER}"
    MessageBox MB_OK|MB_ICONSTOP "ZP AudViz is installed in $0. Uninstall that copy before choosing a different folder." /SD IDOK
    SetErrorLevel 1
    Abort
  ${EndIf}
  !insertmacro CheckLibraries
  SetOutPath "$INSTDIR"
  ClearErrors
  WriteUninstaller "$INSTDIR\${UNINSTALLER}"
  WriteRegStr ${HIVE} "${PRODUCT}" "DisplayName" "ZP AudViz"
  WriteRegStr ${HIVE} "${PRODUCT}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr ${HIVE} "${PRODUCT}" "InstallLocation" "$INSTDIR"
  WriteRegStr ${HIVE} "${PRODUCT}" "UninstallString" '$\"$INSTDIR\${UNINSTALLER}$\"'
  WriteRegDWORD ${HIVE} "${PRODUCT}" "NoModify" 1
  WriteRegDWORD ${HIVE} "${PRODUCT}" "NoRepair" 1
  IfErrors 0 +2
    Abort "Could not create the uninstall entry."
  !insertmacro Payload Install
  ClearErrors
  !insertmacro Classes Register 32
  ${If} ${RunningX64}
    !insertmacro Classes Register 64
  ${EndIf}
  IfErrors 0 +2
    Abort "Could not register the DirectShow classes."
SectionEnd

Section "Uninstall"
  SetRegView 32
  ReadRegStr $0 ${HIVE} "${PRODUCT}" "InstallLocation"
  ${If} $0 != $INSTDIR
    Abort "This folder does not match the installed ZP AudViz location."
  ${EndIf}
  !insertmacro CheckLibraries
  !insertmacro Classes Unregister 32
  ${If} ${RunningX64}
    !insertmacro Classes Unregister 64
  ${EndIf}
  SetRegView 32
  !insertmacro Payload Remove
  DeleteRegKey ${HIVE} "${PRODUCT}"
  Delete "$INSTDIR\${UNINSTALLER}"
  SetOutPath "$TEMP"
  RMDir "$INSTDIR\Plugins\projectM\x86"
  RMDir "$INSTDIR\Plugins\projectM\x64"
  RMDir "$INSTDIR\Plugins\projectM\presets"
  RMDir "$INSTDIR\Plugins\projectM\notices"
  RMDir "$INSTDIR\Plugins\projectM"
  RMDir "$INSTDIR\Plugins"
  RMDir "$INSTDIR\VizEffects"
  RMDir "$INSTDIR\ZPAudViz-notices"
  RMDir "$INSTDIR"
SectionEnd
