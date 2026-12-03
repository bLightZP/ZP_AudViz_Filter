[CmdletBinding()]
param(
    [ValidateSet('x86','x64','all')][string]$Architecture = 'all',
    [ValidateSet('Debug','Release','all')][string]$Configuration = 'all',
    [string]$OutputDirectory,
    [string]$VisualStudioPath,
    [switch]$AddressSanitizer
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $VisualStudioPath
if (!$vsPath) { $vsPath = & $vswherePath -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
if (!$vsPath) { throw 'Visual Studio C++ tools are required.' }
$ctestPath = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
if ($OutputDirectory) { New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null }
$architectures = if ($Architecture -eq 'all') { @('x86','x64') } else { @($Architecture) }
$configurations = if ($Configuration -eq 'all') { @('Debug','Release') } else { @($Configuration) }
$savedAsanOptions = [Environment]::GetEnvironmentVariable('ASAN_OPTIONS', 'Process')
try {
if ($AddressSanitizer) { $env:ASAN_OPTIONS = 'halt_on_error=1:abort_on_error=0' }
foreach ($arch in $architectures) {
    foreach ($config in $configurations) {
        $preset = $arch + '-' + $config.ToLowerInvariant()
        if ($AddressSanitizer) { $preset += '-asan' }
        $buildDir = Join-Path $projectRoot "out\$preset"
        if (!(Test-Path -LiteralPath (Join-Path $buildDir 'CTestTestfile.cmake'))) {
            throw "Build $preset first with Build.ps1 -SkipTests."
        }
        # Exclude preview/measurement harnesses. These are correctness tests,
        # not throughput qualification or extended resource-sampling runs.
        if ($OutputDirectory) {
            $logPath = Join-Path $OutputDirectory "$preset-tests.log"
            & $ctestPath --test-dir $buildDir --label-exclude 'renderer|benchmark|performance|exhaustive' --output-on-failure *> $logPath
            $testResult = $LASTEXITCODE
            Get-Content -LiteralPath $logPath
            Copy-Item -LiteralPath (Join-Path $buildDir 'Testing\Temporary\LastTest.log') -Destination (Join-Path $OutputDirectory "$preset-ctest.log")
        } else {
            & $ctestPath --test-dir $buildDir --label-exclude 'renderer|benchmark|performance|exhaustive' --output-on-failure
            $testResult = $LASTEXITCODE
        }
        if ($testResult -ne 0) { throw "Headless correctness failed: $preset" }
    }
}
} finally {
    [Environment]::SetEnvironmentVariable('ASAN_OPTIONS', $savedAsanOptions, 'Process')
}
