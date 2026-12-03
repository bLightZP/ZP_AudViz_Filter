[CmdletBinding()]
param([Parameter(Mandatory)][string]$BuildDirectory, [string]$OtherBuildDirectory)
$ErrorActionPreference = 'Stop'
$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
if ($OtherBuildDirectory) { $OtherBuildDirectory = (Resolve-Path -LiteralPath $OtherBuildDirectory).Path }
$work = Join-Path $BuildDirectory ('Testing\scripts-' + [guid]::NewGuid().ToString('N'))
$originalLocal = $env:LOCALAPPDATA
$utf8 = [Text.UTF8Encoding]::new($false)
function Run-Probe($name, $color, $gate, $build) {
    $run = Join-Path $work $name
    $effects = Join-Path $run 'VizEffects'
    New-Item -ItemType Directory -Path $effects -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $build 'scene_tests.exe') -Destination $run
    Copy-Item -LiteralPath (Join-Path $BuildDirectory 'VizEffects\NativeCommon.hlsli') -Destination $effects
    $rgb = if ($color -eq 'red') { '1,0,0' } else { '0,1,0' }
    [IO.File]::WriteAllText((Join-Path $effects 'Pigment.hlsli'), "float3 pigment() { return float3($rgb); }", $utf8)
    $shader = @(
        '// @effect 20001 | External probe'
        '#include "NativeCommon.hlsli"'
        '#include "Pigment.hlsli"'
        'float4 ps_main(Vertex v) : SV_TARGET { return float4(pigment(),1); }'
    ) -join [Environment]::NewLine
    [IO.File]::WriteAllText((Join-Path $run 'sample.txt'), $shader, $utf8)
    $probeArgs = @('script-test',$run,$color)
    if ($gate) { $probeArgs += $gate }
    Push-Location $run
    try {
        & (Join-Path $run 'scene_tests.exe') @probeArgs
        if ($LASTEXITCODE) { throw "External effects probe failed in $name" }
    } finally { Pop-Location }
    $cache = Join-Path $env:LOCALAPPDATA 'Inmatrix\ZPAudViz\ShaderCache'
    foreach ($file in @('Duplicate.hlsl.log','Invalid.hlsl.log')) {
        if (!(Test-Path -LiteralPath (Join-Path $cache $file))) { throw "Missing diagnostic $file" }
    }
}
try {
    $env:LOCALAPPDATA = Join-Path $work 'prime-user'
    $install = Join-Path $work 'isolated-filter'
    New-Item -ItemType Directory -Path $install -Force | Out-Null
    $dll = Join-Path $install 'ZPAudViz.dll'
    Copy-Item -LiteralPath (Join-Path $BuildDirectory 'ZPAudViz.dll') -Destination $dll
    $graph = Join-Path $BuildDirectory 'audviz_tests.exe'
    & $graph $dll script-catalog 1
    if ($LASTEXITCODE) { throw 'DLL-only installation exposed unexpected presets.' }
    Run-Probe prime red $null $BuildDirectory
    $prime = @(Get-ChildItem (Join-Path $env:LOCALAPPDATA 'Inmatrix\ZPAudViz\ShaderCache') -Filter *.bin)
    if ($prime.Count -ne 1) { throw 'Expected exactly one successful compiled shader package.' }
    $pack = Join-Path $install 'VizEffects'
    New-Item -ItemType Directory -Path $pack | Out-Null
    foreach ($leaf in @('Example.hlsl','NativeCommon.hlsli','Pigment.hlsli')) {
        Copy-Item -LiteralPath (Join-Path $work ("prime\VizEffects\" + $leaf)) -Destination $pack
    }
    & $graph $dll script-catalog 2
    if ($LASTEXITCODE) { throw 'Installed script missing from COM catalog.' }
    $env:LOCALAPPDATA = Join-Path $work 'test-user'
    Run-Probe cold red $prime[0].BaseName $BuildDirectory
    $cache = Join-Path $env:LOCALAPPDATA 'Inmatrix\ZPAudViz\ShaderCache'
    $bin = Get-Item -LiteralPath (Join-Path $cache $prime[0].Name)
    $stamp = [datetime]::new(2001,1,1,0,0,0,[DateTimeKind]::Utc)
    $bin.LastWriteTimeUtc = $stamp
    if (!$OtherBuildDirectory) { $OtherBuildDirectory = $BuildDirectory }
    Run-Probe warm red $null $OtherBuildDirectory
    if ((Get-Item $bin.FullName).LastWriteTimeUtc -ne $stamp -or @(Get-ChildItem $cache -Filter *.bin).Count -ne 1) {
        throw 'Warm run did not reuse the same bytecode across working directories.'
    }
    [IO.File]::WriteAllBytes($bin.FullName,[byte[]]@(1,2,3))
    Run-Probe repaired red $null $BuildDirectory
    if ((Get-Item $bin.FullName).Length -ne $prime[0].Length) { throw 'Damaged cache entry was not repaired.' }
    Run-Probe changed green $null $BuildDirectory
    if (@(Get-ChildItem $cache -Filter *.bin).Count -ne 2) { throw 'Changed include did not invalidate dependent shader.' }
    Write-Output 'PASS: discovery, all three centered dots, paused activation, cache reuse/repair/invalidation and compiler errors'
} finally {
    $env:LOCALAPPDATA = $originalLocal
    if ($work -and (Test-Path -LiteralPath $work)) {
        $parent = [IO.Path]::GetFullPath((Join-Path $BuildDirectory 'Testing'))
        $target = (Resolve-Path -LiteralPath $work).Path
        if ([IO.Path]::GetDirectoryName($target) -eq $parent -and [IO.Path]::GetFileName($target) -match '^scripts-[0-9a-f]{32}$') {
            Remove-Item -LiteralPath $target -Recurse -Force
        }
    }
}
