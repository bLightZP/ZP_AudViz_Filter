[CmdletBinding()]
param(
    [string]$Dcc32 = 'C:\Program Files (x86)\Borland\Delphi7\Bin\DCC32.EXE',
    [string]$Dcc64 = 'C:\Program Files (x86)\Embarcadero\Studio\20.0\bin\dcc64.exe'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
Push-Location $projectRoot
try {
    New-Item -ItemType Directory -Path 'out\delphi-x86','out\delphi-x64' -Force | Out-Null
    $delphi32Root = Split-Path (Split-Path $Dcc32)
    $delphi64Root = Split-Path (Split-Path $Dcc64)
    & $Dcc32 -B -Q '-Eout\delphi-x86' '-Nout\delphi-x86' "-Uinterop\delphi;$delphi32Root\Lib" 'interop\delphi\AudVizProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 7 probe compilation failed' }
    & $Dcc64 -B -Q '-Eout\delphi-x64' '-N0out\delphi-x64' "-Uinterop\delphi;$delphi64Root\lib\win64\release" '-NSSystem;System.Win;Winapi' 'interop\delphi\AudVizProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 10.3 probe compilation failed' }
    & $Dcc32 -B -Q '-Eout\delphi-x86' '-Nout\delphi-x86' "-Uinterop\delphi;$delphi32Root\Lib" 'interop\delphi\EffectsProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 7 effects probe compilation failed' }
    & $Dcc64 -B -Q '-Eout\delphi-x64' '-N0out\delphi-x64' "-Uinterop\delphi;$delphi64Root\lib\win64\release" '-NSSystem;System.Win;Winapi' 'interop\delphi\EffectsProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 10.3 effects probe compilation failed' }
    & $Dcc32 -B -Q '-Eout\delphi-x86' '-Nout\delphi-x86' "-Uinterop\delphi;$delphi32Root\Lib" 'interop\delphi\StandaloneProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 7 standalone binding compilation failed' }
    & $Dcc64 -B -Q '-Eout\delphi-x64' '-N0out\delphi-x64' "-Uinterop\delphi;$delphi64Root\lib\win64\release" '-NSSystem;System.Win;Winapi' 'interop\delphi\StandaloneProbe.dpr'
    if ($LASTEXITCODE -ne 0) { throw 'Delphi 10.3 standalone binding compilation failed' }
    foreach ($arch in @('x86','x64')) {
        foreach ($configuration in @('debug','release')) {
            & (Join-Path $projectRoot "out\delphi-$arch\AudVizProbe.exe") (Join-Path $projectRoot "out\$arch-$configuration\ZPAudViz.dll")
            if ($LASTEXITCODE -ne 0) { throw "Delphi ABI probe failed: $arch-$configuration" }
            & (Join-Path $projectRoot "out\delphi-$arch\EffectsProbe.exe") (Join-Path $projectRoot "out\$arch-$configuration\ZPAudViz.dll")
            if ($LASTEXITCODE -ne 0) { throw "Delphi effects probe failed: $arch-$configuration" }
            & (Join-Path $projectRoot "out\delphi-$arch\StandaloneProbe.exe") (Join-Path $projectRoot "out\$arch-$configuration\ZPAudViz.dll")
            if ($LASTEXITCODE -ne 0) { throw "Standalone Delphi binding failed: $arch-$configuration" }
        }
    }
} finally { Pop-Location }
