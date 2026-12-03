@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
rem Let Windows PowerShell use its own modules when launched from PowerShell 7.
set "PSModulePath="
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "installer\Build-Installer.ps1" -BuildRelease
if errorlevel 1 goto Failed
copy /B /Y "out\ZPAudViz-Setup.exe" "ZPAudViz-Setup.exe" >nul
if errorlevel 1 goto Failed
echo Installer ready: "%~dp0ZPAudViz-Setup.exe"
popd
exit /b 0

:Failed
echo ERROR: Installer build or copy failed.
popd
exit /b 1
