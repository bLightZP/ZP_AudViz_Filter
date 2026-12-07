[CmdletBinding()]
param(
    [string]$MakeNsis = "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
    [switch]$BuildRelease,
    [switch]$CopyToRoot
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$project = Get-Content -Raw -LiteralPath (Join-Path $root 'CMakeLists.txt')
if ($project -notmatch 'project\(ZPAudViz VERSION ([\d.]+) ') { throw 'Missing ZPAudViz project version' }
$version = $Matches[1]
foreach ($arch in 'x86', 'x64') {
    $release = Join-Path $root "out\$arch-release"
    if ($BuildRelease) {
        # Ninja caches the full compiler path. Reuse the configured MSVC host
        # tools for each target, including trees created with Build.ps1 -CrossHost.
        $cache = Join-Path $release 'CMakeCache.txt'
        $crossHost = (Test-Path -LiteralPath $cache) -and
            (Select-String -Quiet -LiteralPath $cache -Pattern '^CMAKE_CXX_COMPILER:FILEPATH=.*[\\/](Hostx64[\\/]x86|Hostx86[\\/]x64)[\\/]cl\.exe$')
        & (Join-Path $root 'Build.ps1') -Architecture $arch -Configuration Release -SkipTests -CrossHost:$crossHost
    }
    $filter = Get-Item -LiteralPath (Join-Path $release 'ZPAudViz.dll')
    if ($filter.VersionInfo.ProductVersion -ne $version) {
        throw "Rebuild the $arch Release filter for version $version before packaging."
    }
    foreach ($file in 'ZPAudViz.dll', "Plugins\projectM\$arch\ZPAudVizProjectM.dll") {
        $path = Join-Path $release $file
        if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Build the $arch Release target first. Missing $path" }
        $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($path))
        try {
            $reader.BaseStream.Position = 0x3c
            $reader.BaseStream.Position = $reader.ReadInt32()
            $pe = $reader.ReadInt32()
            $machine = $reader.ReadUInt16()
            $expected = if ($arch -eq 'x86') { 0x014c } else { 0x8664 }
            if ($pe -ne 0x4550 -or $machine -ne $expected) { throw "Unexpected PE architecture in $path" }
        } finally { $reader.Dispose() }
    }
}
$stage = New-Item -ItemType Directory -Force -Path (Join-Path $root 'out\installer')
$license = [IO.File]::ReadAllText((Join-Path $root 'plugins\projectM\Preset-Licenses.txt'))
# The native NSIS rich-edit page recognizes a UTF-16LE byte-order mark.
[IO.File]::WriteAllText((Join-Path $stage.FullName 'Preset-Licenses-UTF16.txt'), $license, [Text.Encoding]::Unicode)
& $MakeNsis /V3 "/DPRODUCT_VERSION=$version" (Join-Path $PSScriptRoot 'ZPAudViz.nsi')
if ($LASTEXITCODE -ne 0) { throw "makensis failed with exit code $LASTEXITCODE" }
$installer = Get-Item -LiteralPath (Join-Path $root "out\ZPAudViz_$version.exe")
if ($CopyToRoot) {
    $installer = Copy-Item -LiteralPath $installer.FullName -Destination $root -PassThru -Force
}
Write-Host "Installer ready: $($installer.FullName)"
$installer
