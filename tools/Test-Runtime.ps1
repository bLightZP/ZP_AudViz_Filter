[CmdletBinding()]
param(
    [ValidateSet('x86','x64','all')][string]$Architecture='all',
    [ValidateRange(1,10000)][int]$ReconnectCycles=1000,
    [string]$OutputDirectory=(Join-Path (Split-Path $PSScriptRoot -Parent) 'out\runtime-stress')
)
$ErrorActionPreference='Stop'
$projectRoot=Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
foreach($arch in $(if($Architecture -eq 'all'){@('x86','x64')}else{@($Architecture)})) {
    $buildDir=Join-Path $projectRoot "out\$arch-release"
    $exe=Join-Path $buildDir 'audviz_tests.exe'
    $dll=Join-Path $buildDir 'ZPAudViz.dll'
    $stdout=Join-Path $OutputDirectory "$arch-lifecycle.stdout.log"
    $stderr=Join-Path $OutputDirectory "$arch-lifecycle.stderr.log"
    $samples=[Collections.Generic.List[object]]::new()
    $start=[DateTime]::UtcNow
    $process=Start-Process -FilePath $exe -ArgumentList @(('"'+$dll+'"'),'lifecycle',"$ReconnectCycles") -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
    do {
        $process.Refresh()
        if(!$process.HasExited) {
            $samples.Add([ordered]@{elapsedSeconds=([DateTime]::UtcNow-$start).TotalSeconds;privateBytes=$process.PrivateMemorySize64;handles=$process.HandleCount;threads=$process.Threads.Count})
        }
    } while(!$process.WaitForExit(1000))
    $process.WaitForExit()
    $record=[ordered]@{architecture=$arch;scenario='active video detach/reconnect with exact audio verification; not full process create/release durability';reconnectCycles=$ReconnectCycles;exitCode=$process.ExitCode;elapsedSeconds=([DateTime]::UtcNow-$start).TotalSeconds;dllSha256=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash;harnessSha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;observations=$samples.ToArray()}
    $record | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $OutputDirectory "$arch-lifecycle.json") -Encoding utf8
    Write-Output "$arch reconnect stress: exit $($process.ExitCode)"
    if($process.ExitCode -ne 0){Get-Content -LiteralPath $stderr;throw "$arch runtime stress failed"}
}
