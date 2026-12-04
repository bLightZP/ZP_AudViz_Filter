param([Parameter(Mandatory)][string]$BuildDirectory, [string]$OtherBuildDirectory = $BuildDirectory)
$ErrorActionPreference = 'Stop'
$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
$OtherBuildDirectory = (Resolve-Path -LiteralPath $OtherBuildDirectory).Path
$fixture = Join-Path $BuildDirectory ('library-test-' + [Guid]::NewGuid().ToString())
[void](New-Item -ItemType Directory -Path $fixture)
$previous = $env:LOCALAPPDATA
$previousMachine = $env:ProgramData
try {
    $env:ProgramData = Join-Path $fixture 'machine'
    [void](New-Item -ItemType Directory -Path $env:ProgramData)
    $env:LOCALAPPDATA = Join-Path $fixture 'first-user'
    function Run-Phase($build, $mode) {
        & (Join-Path $build 'audviz_tests.exe') (Join-Path $build 'ZPAudViz.dll') $mode $fixture
        if ($LASTEXITCODE) { throw "$mode failed ($LASTEXITCODE)" }
    }
    $source = Join-Path $fixture 'Pulse.hlsl'
    $helper = Join-Path $fixture 'Local.hlsli'
    $preset = Join-Path $fixture 'Personal.milk'
    Set-Content -Encoding ASCII $source @(
        '// @effect 1729003 | Library test shader'
        '#include "Local.hlsli"'
        'float4 ps_main(Vertex v) : SV_TARGET { return float4(v.uv, response.x, 1); }'
    )
    Set-Content -Encoding ASCII $helper '#include "NativeCommon.hlsli"'
    Set-Content -Encoding ASCII (Join-Path $fixture 'bad.hlsl') @('// @effect 1729004 | Missing helper', '#include "missing.hlsli"')
    Set-Content -Encoding ASCII (Join-Path $fixture 'bad.milk') 'invalid preset'
    Copy-Item -LiteralPath (Join-Path $BuildDirectory 'Plugins/projectM/presets/Resonant Tide.milk') -Destination $preset
    Run-Phase $BuildDirectory 'library-add'
    $personal = Join-Path $env:ProgramData 'ZP AudViz Effects'
    $copy = @(Get-ChildItem -LiteralPath $personal -Recurse -Filter 'Pulse.hlsl')
    if ($copy.Count -ne 1 -or !(Test-Path (Join-Path $copy[0].DirectoryName 'Local.hlsli')) -or
        !(Test-Path (Join-Path $copy[0].DirectoryName 'NativeCommon.hlsli'))) { throw 'Incomplete shader import' }
    foreach ($original in @($source, $helper, $preset)) {
        if (!(Test-Path -LiteralPath $original)) { throw "Original lost: $original" }
        Move-Item -LiteralPath $original -Destination ($original + '.original')
    }
    $env:LOCALAPPDATA = Join-Path $fixture 'second-user'
    Run-Phase $OtherBuildDirectory 'library-use'
    Run-Phase $BuildDirectory 'library-check'
    if (@(Get-ChildItem -LiteralPath $personal -Recurse -File | Where-Object Extension -in '.hlsl','.milk').Count) {
        throw 'Imported files left behind'
    }
} finally {
    $env:ProgramData = $previousMachine
    $env:LOCALAPPDATA = $previous
    if ((Split-Path -Parent $fixture) -eq $BuildDirectory -and (Split-Path -Leaf $fixture) -match '^library-test-[0-9a-f-]{36}$') {
        $testLibrary = Join-Path $fixture 'machine/ZP AudViz Effects'
        if (Test-Path -LiteralPath $testLibrary -PathType Container) {
            # Production protects the root from deletion. Release only this disposable fixture.
            $sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
            & "$env:SystemRoot\System32\icacls.exe" $testLibrary /grant "*${sid}:(F)" /L | Out-Null
            if ($LASTEXITCODE) { throw 'Cannot release the temporary library root' }
        }
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
