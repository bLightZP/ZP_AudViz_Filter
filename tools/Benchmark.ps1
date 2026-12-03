[CmdletBinding()]
param(
    [ValidateSet('x86','x64','all')][string]$Architecture = 'all',
    [ValidateSet('evr','madvr','mpcvr')][string[]]$Renderer = @('evr','madvr','mpcvr'),
    [ValidateRange(1,3600)][int]$Seconds = 600,
    [switch]$NativeWindow,
    [string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
if (!$OutputDirectory) { $OutputDirectory = Join-Path $projectRoot ('out\bench-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$architectures = if ($Architecture -eq 'all') { @('x86','x64') } else { @($Architecture) }
$environmentData = [ordered]@{
    capturedUtc = [DateTime]::UtcNow.ToString('o')
    cpu = @(Get-CimInstance Win32_Processor -ErrorAction SilentlyContinue | Select-Object Name)
    memory = Get-CimInstance Win32_ComputerSystem -ErrorAction SilentlyContinue | Select-Object TotalPhysicalMemory
    graphics = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Select-Object Name,DriverVersion,CurrentHorizontalResolution,CurrentVerticalResolution,CurrentRefreshRate)
    os = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue | Select-Object Caption,Version,BuildNumber
    environmentQueryNote = 'Unavailable CIM fields are null/empty; this can occur in restricted sessions. They are not zero-valued measurements.'
    rendererSettings = 'Current installed settings, untouched. Not a physical 4K display qualification.'
    viewportProfile = $(if($NativeWindow){'One-to-one popup window; larger-than-desktop regions can be clipped'}else{'Windowed preview approximately 960x580'})
    secondsPerRun = $Seconds
}
$environmentData | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'environment.json') -Encoding utf8
$results = @()
foreach ($arch in $architectures) {
    $buildDir = Join-Path $projectRoot "out\$arch-release"
    $exe = Join-Path $buildDir 'audviz_tests.exe'
    $dll = Join-Path $buildDir 'ZPAudViz.dll'
    if (!(Test-Path -LiteralPath $exe) -or !(Test-Path -LiteralPath $dll)) { throw "Build Release $arch first with Build.ps1" }
    foreach ($rendererName in $Renderer) {
        foreach ($dimensions in @(@(1920,1080),@(2560,1440),@(3840,2160))) {
            $name = "$arch-$rendererName-$($dimensions[0])x$($dimensions[1])"
            Write-Output "Measuring $name for $Seconds seconds"
            # Separate processes and serial runs avoid renderer/GPU contention.
            $savedPreference = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            $harnessArguments = @($dll,'renderer',$rendererName,$dimensions[0],$dimensions[1],$Seconds)
            if($NativeWindow){$harnessArguments += 'native'}
            $lines = @(& $exe @harnessArguments 2>&1)
            $processResult = $LASTEXITCODE
            $ErrorActionPreference = $savedPreference
            $lines | ForEach-Object { $_.ToString() } | Set-Content -LiteralPath (Join-Path $OutputDirectory ($name + '.log')) -Encoding utf8
            $record = [ordered]@{ architecture=$arch; renderer=$rendererName; width=$dimensions[0]; height=$dimensions[1]; seconds=$Seconds; exitCode=$processResult; dllSha256=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash; harnessSha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash; measurement=$null }
            $measurement = $lines | ForEach-Object { $_.ToString() } | Where-Object { $_.StartsWith('{"renderer"') } | Select-Object -Last 1
            if ($measurement) { $record.measurement = $measurement | ConvertFrom-Json }
            $results += [pscustomobject]$record
            $results | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'results.json') -Encoding utf8
            Write-Output "Recorded $name (exit $processResult)"
        }
    }
}
Write-Output "Evidence: $OutputDirectory"
