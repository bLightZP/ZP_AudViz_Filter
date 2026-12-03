[CmdletBinding()]
param([Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
# Check the files intentionally bundled by CMake. User presets in a local
# staging directory do not become part of the redistributable pack.
$staged = Join-Path $build 'Plugins\projectM'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$source = [IO.Compression.ZipFile]::OpenRead((Join-Path $staged 'projectM-source.zip'))
try {
    $notice = Get-Content -LiteralPath (Join-Path $staged 'Preset-Licenses.txt') -Encoding UTF8
    if (!$source.GetEntry('Preset-Licenses.txt')) { throw 'Missing installer license document in source zip.' }
    $bundled = @($source.Entries | Where-Object { $_.FullName -match '^presets/[^/]+\.milk$' })
    if (!$bundled.Count) { throw 'The source zip contains no presets.' }
    foreach ($preset in $bundled) {
        if ($notice -cnotcontains $preset.Name -or !(Test-Path -LiteralPath (Join-Path $staged $preset.FullName))) {
            throw "Missing staged preset or installer license entry for $($preset.Name)"
        }
    }
} finally { $source.Dispose() }
$work = Join-Path $build ('Testing\projectm-' + [guid]::NewGuid().ToString('N'))
$pack = Join-Path $work 'Plugins\projectM'
$presets = Join-Path $pack 'presets'
New-Item -ItemType Directory -Path $presets -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $build 'ZPAudViz.dll') -Destination $work
$arch = if ((Split-Path $build -Leaf).StartsWith('x64-')) { 'x64' } else { 'x86' }
$archDir = New-Item -ItemType Directory -Path (Join-Path $pack $arch)
Copy-Item -LiteralPath (Join-Path $build "Plugins\projectM\$arch\ZPAudVizProjectM.dll") -Destination $archDir.FullName
$probe = Join-Path $build 'audviz_tests.exe'
$dll = Join-Path $work 'ZPAudViz.dll'
& $probe $dll script-catalog 1
if ($LASTEXITCODE) { throw 'Plugin without a preset should leave the built-in catalog intact.' }
Copy-Item -LiteralPath (Join-Path $build 'Plugins\projectM\presets\Resonant Tide.milk') -Destination (Join-Path $presets 'User Tide.milk')
[IO.File]::WriteAllText((Join-Path $presets 'Broken.milk'), 'invalid preset')
& $probe $dll projectm-user-pack
if ($LASTEXITCODE) { throw 'User preset discovery, rendering or failure recovery failed.' }
