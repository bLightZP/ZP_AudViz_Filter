[CmdletBinding()]
param(
    [ValidateSet('x86', 'x64', 'all')][string]$Architecture = 'all',
    [ValidateSet('Debug', 'Release', 'all')][string]$Configuration = 'all',
    [switch]$SkipTests,
    [switch]$Fresh,
    [string]$VisualStudioPath,
    [switch]$CrossHost,
    [switch]$AddressSanitizer
)
$ErrorActionPreference = 'Stop'
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $VisualStudioPath
if (!$vsPath) {
    if (!(Test-Path -LiteralPath $vswherePath)) { throw 'Visual Studio Installer/vswhere or -VisualStudioPath is required.' }
    $vsPath = & $vswherePath -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (!$vsPath) { throw 'Install Visual Studio C++ desktop tools and Windows 10/11 SDK.' }
$cmakePath = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ctestPath = Join-Path (Split-Path $cmakePath) 'ctest.exe'
$ninjaDir = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
$architectures = if ($Architecture -eq 'all') { @('x86','x64') } else { @($Architecture) }
$configurations = if ($Configuration -eq 'all') { @('Debug','Release') } else { @($Configuration) }
$savedEnvironment = @{}
Get-ChildItem Env: | ForEach-Object { $savedEnvironment[$_.Name] = $_.Value }
Push-Location $PSScriptRoot
try {
    foreach ($arch in $architectures) {
        # A clean environment for each architecture prevents cross-bitness PATH/LIB leakage.
        Get-ChildItem Env: | Where-Object { !$savedEnvironment.ContainsKey($_.Name) } | ForEach-Object { Remove-Item -LiteralPath ('Env:' + $_.Name) }
        foreach ($name in $savedEnvironment.Keys) { Set-Item -LiteralPath ('Env:' + $name) -Value $savedEnvironment[$name] }
        $vcvarsPath = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsall.bat'
        $compilerArchitecture = if ($CrossHost) { if ($arch -eq 'x86') { 'x64_x86' } else { 'x86_x64' } } else { $arch }
        $compilerEnv = & $env:ComSpec /d /c "call `"$vcvarsPath`" $compilerArchitecture >nul && set"
        if ($LASTEXITCODE -ne 0) { throw "vcvarsall failed for $arch" }
        foreach ($line in $compilerEnv) { if ($line -match '^([^=]+)=(.*)$') { Set-Item -LiteralPath ('Env:' + $Matches[1]) -Value $Matches[2] } }
        $env:PATH = $ninjaDir + ';' + $env:PATH
        foreach ($config in $configurations) {
            $preset = $arch + '-' + $config.ToLowerInvariant()
            $buildName = if ($AddressSanitizer) { $preset + '-asan' } else { $preset }
            $buildDirectory = Join-Path $PSScriptRoot "out\$buildName"
            $cachePath = Join-Path $buildDirectory 'CMakeCache.txt'
            if (!$Fresh -and (Test-Path -LiteralPath $cachePath)) {
                $cachedCompiler = @(Get-Content -LiteralPath $cachePath | Where-Object { $_ -match '^CMAKE_CXX_COMPILER:FILEPATH=' })
                if ($cachedCompiler.Count -eq 1) {
                    $cachedPath = $cachedCompiler[0].Substring($cachedCompiler[0].IndexOf('=') + 1)
                    $requestedPath = (Get-Command cl.exe -ErrorAction Stop).Source
                    if ([IO.Path]::GetFullPath($cachedPath) -ine [IO.Path]::GetFullPath($requestedPath)) {
                        throw "Cached compiler differs from the requested toolchain for $buildName. Rerun with -Fresh to select $requestedPath."
                    }
                }
            }
            $configureArguments = @('--preset', $preset, '-B', $buildDirectory, "-DZP_ENABLE_ASAN=$([int][bool]$AddressSanitizer)")
            if ($Fresh) { $configureArguments += '--fresh' }
            & $cmakePath @configureArguments
            if ($LASTEXITCODE -ne 0) { throw "Configure failed: $preset" }
            & $cmakePath --build $buildDirectory
            if ($LASTEXITCODE -ne 0) { throw "Build failed: $preset" }
            & (Join-Path $PSScriptRoot 'tools\Verify-PE.ps1') -Path (Join-Path $buildDirectory 'ZPAudViz.dll') -Architecture $arch
            if ($AddressSanitizer) {
                $runtimeArch = if ($arch -eq 'x64') { 'x86_64' } else { 'i386' }
                $runtime = Join-Path $env:VCToolsInstallDir "bin\Hostx64\$arch\clang_rt.asan_dynamic-$runtimeArch.dll"
                if (!(Test-Path -LiteralPath $runtime)) { throw 'Install the Visual Studio C++ AddressSanitizer component.' }
                Copy-Item -LiteralPath $runtime -Destination $buildDirectory -Force
                $debugRuntime = Join-Path $env:VCToolsInstallDir "bin\Hostx64\$arch\clang_rt.asan_dbg_dynamic-$runtimeArch.dll"
                if (Test-Path -LiteralPath $debugRuntime) { Copy-Item -LiteralPath $debugRuntime -Destination $buildDirectory -Force }
            }
            if (!$SkipTests) {
                $testArguments = @('--test-dir', $buildDirectory, '--output-on-failure')
                if ($AddressSanitizer) { $testArguments += @('--label-exclude', 'renderer|benchmark|performance') }
                & $ctestPath @testArguments
                if ($LASTEXITCODE -ne 0) { throw "Tests failed: $preset" }
            }
            & (Join-Path $PSScriptRoot 'tools\Write-BuildManifest.ps1') -BuildDirectory $buildDirectory -Architecture $arch -Configuration $config -AddressSanitizer:$AddressSanitizer
        }
    }
} finally {
    Pop-Location
    Get-ChildItem Env: | Where-Object { !$savedEnvironment.ContainsKey($_.Name) } | ForEach-Object { Remove-Item -LiteralPath ('Env:' + $_.Name) }
    foreach ($name in $savedEnvironment.Keys) { Set-Item -LiteralPath ('Env:' + $name) -Value $savedEnvironment[$name] }
}
