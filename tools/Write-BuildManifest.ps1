param([Parameter(Mandatory)][string]$BuildDirectory, [string]$Architecture, [string]$Configuration, [switch]$AddressSanitizer)
$projectRoot = Split-Path $PSScriptRoot -Parent
$catalog = Get-Content -LiteralPath (Join-Path $projectRoot 'effects/catalog.json') -Raw | ConvertFrom-Json
$cache = Get-Content -LiteralPath (Join-Path $BuildDirectory 'CMakeCache.txt')
function Get-ConfiguredTool([string]$Name) {
    $entry = @($cache | Where-Object { $_ -match "^${Name}:FILEPATH=" })
    if ($entry.Count -ne 1) { throw "Missing configured tool: $Name" }
    $toolPath = $entry[0].Substring($entry[0].IndexOf('=') + 1)
    if (!(Test-Path -LiteralPath $toolPath)) { throw "Configured tool does not exist: $toolPath" }
    return $toolPath
}
$compilerPath = Get-ConfiguredTool 'CMAKE_CXX_COMPILER'
$linkerPath = Get-ConfiguredTool 'CMAKE_LINKER'
$sourceFiles = @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'include'),(Join-Path $projectRoot 'src'),(Join-Path $projectRoot 'shaders'),(Join-Path $projectRoot 'VizEffects'),(Join-Path $projectRoot 'tests'),(Join-Path $projectRoot 'interop') -Recurse -File)
$sourceFiles = @($sourceFiles | Where-Object { $_.Extension -notin @('.dcu','.obj','.pdb','.exe','.dll','.ilk','.idb') })
$sourceFiles += @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'effects') -Recurse -File)
$sourceFiles += @(Get-Item -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt'),(Join-Path $projectRoot 'CMakePresets.json'),(Join-Path $projectRoot 'Build.ps1'))
$sourceFiles += @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'tools') -File | Where-Object { $_.Extension -in @('.ps1','.py') })
$sourceFiles += @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'third_party') -Recurse -File)
$sourceFiles += @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'plugins/projectM') -Recurse -File)
$sourceHashes = @($sourceFiles | Sort-Object FullName | ForEach-Object { [ordered]@{ file=$_.FullName.Substring($projectRoot.Length+1); sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() } })
$versionEntry = @($cache | Where-Object { $_ -match '^CMAKE_PROJECT_VERSION:STATIC=(.+)$' })
if ($versionEntry.Count -ne 1) { throw 'Missing configured project version' }
$manifest = [ordered]@{
    stage = 'Milestone 3 projectM plugin; throughput qualification pending'
    version = $versionEntry[0].Split('=', 2)[1]
    architecture = $Architecture
    configuration = $Configuration
    addressSanitizer = [bool]$AddressSanitizer
    createdUtc = [DateTime]::UtcNow.ToString('o')
    msvcToolsVersion = $env:VCToolsVersion
    compilerPath = $compilerPath
    compilerFileVersion = (Get-Item -LiteralPath $compilerPath).VersionInfo.FileVersion
    linkerPath = $linkerPath
    linkerFileVersion = (Get-Item -LiteralPath $linkerPath).VersionInfo.FileVersion
    windowsSdkVersion = $env:WindowsSDKVersion
    runtime = 'Static MSVC runtime (/MT release, /MTd debug)'
    directShowGuids = 'SDK strmiids.lib precedes uuid.lib; native targets use full linking'
    dllSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'ZPAudViz.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    harnessSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'audviz_tests.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
    sceneHarnessSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'scene_tests.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
    privateTestDllSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'ZPAudVizTest.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    effectHarnessSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'effect_tests.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
    reviewEncoderSha256 = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory 'review_encoder.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
    nativeEffectCount = @($catalog.effects | Where-Object { $_.id -ne 1 }).Count
    catalogRevision = $catalog.catalogRevision
    libraryBaselineCommit = '8c114b1'
    effectContract = 'Separate IZPAudVizEffects prototype; v1 unchanged; not frozen for Stage H'
    baselineCommit = '9dd2348cbf86150050a93425cda4e32e0d6df74e'
    baseClassesRevision = '434f6002bdf9cf9829406c3ff2b33387982d6168'
    sources = $sourceHashes
}
$pluginFile = Join-Path $BuildDirectory "Plugins/projectM/$Architecture/ZPAudVizProjectM.dll"
if ((Test-Path -LiteralPath $pluginFile) -and ($cache -contains 'ZP_BUILD_PROJECTM:BOOL=ON')) {
    $manifest.projectM = [ordered]@{ version='4.1.8'; dllSha256=(Get-FileHash -LiteralPath $pluginFile).Hash.ToLowerInvariant() }
}
$manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $BuildDirectory 'build-manifest.json') -Encoding utf8
