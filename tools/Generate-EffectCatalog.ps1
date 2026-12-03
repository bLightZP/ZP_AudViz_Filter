[CmdletBinding()]
param([Parameter(Mandatory)][string]$InputJson, [string]$OutputHeader, [switch]$ValidateOnly)
$ErrorActionPreference = 'Stop'
$InputJson = (Resolve-Path -LiteralPath $InputJson).Path
$catalog = Get-Content -LiteralPath $InputJson -Raw -Encoding UTF8 | ConvertFrom-Json
$nativeCount = if ($null -ne $catalog.nativeEffectCount) { [int]$catalog.nativeEffectCount } else { 32 }
if ($catalog.schemaVersion -ne 1 -or $nativeCount -lt 1 -or @($catalog.effects).Count -ne $nativeCount + 1) { throw 'Catalog schema/count mismatch' }
$ids = @{}; $keys = @{}; $symbols = @{}
$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add('// Generated from effects/catalog.json; never edit.')
$lines.Add('#pragma once')
$lines.Add('namespace zp::effects {')
$lines.Add("inline constexpr unsigned GeneratedCatalogRevision = $($catalog.catalogRevision);")
function Float-Literal($value) { ([double]$value).ToString('0.0########', [Globalization.CultureInfo]::InvariantCulture) + 'f' }
function Wide-Literal([string]$value) { 'L"' + $value.Replace('\','\\').Replace('"','\"') + '"' }
foreach ($effect in $catalog.effects) {
    if ($ids.ContainsKey([int]$effect.id) -or $keys.ContainsKey($effect.key)) { throw 'Duplicate effect identity' }
    $ids[[int]$effect.id] = $true; $keys[$effect.key] = $true
    if ($effect.key -eq 'RIBBON') { if ($effect.id -ne 1 -or !$effect.ready) { throw 'Ribbon identity must remain available' } }
    elseif ($effect.key -notmatch '^N[0-9]{2,}$' -or $effect.id -ne (1000 + [int]$effect.key.Substring(1))) { throw 'Native ID mismatch' }
    if (@($effect.profiles).Count -ne 3 -or @($effect.palettes).Count -ne 3) { throw 'Three profiles/palettes required' }
    if (@($effect.parameters).Count -lt 1 -or @($effect.parameters).Count -gt 8) { throw 'Parameter capacity' }
    $parameterIds = @{}
    foreach ($p in $effect.parameters) {
        if ($parameterIds.ContainsKey([int]$p.id) -or $p.type -notin @(0,1)) { throw 'Parameter identity/type' }
        $parameterIds[[int]$p.id] = $true
        foreach ($number in @($p.minimum,$p.maximum,$p.initial,$p.step)) {
            if ([double]::IsNaN($number) -or [double]::IsInfinity($number)) { throw 'Nonfinite parameter' }
        }
        if ($p.minimum -gt $p.initial -or $p.initial -gt $p.maximum -or $p.step -le 0) { throw 'Parameter range/default' }
        if ($p.type -eq 1 -and ($p.step -ne 1 -or $p.initial -ne [math]::Floor($p.initial))) { throw 'Integer parameter range' }
    }
    if (!$parameterIds.ContainsKey([int]$effect.paletteParameter)) { throw 'Missing palette control' }
    foreach ($p in $effect.profiles) {
        # Orrery uses raySteps as a bounded ring tessellation count; Julia uses
        # iterations for its 2D escape-time detail. Keep other loop caps unchanged.
        $stepLimit = if ($effect.id -eq 1008) { 256 } else { 128 }
        $iterationLimit = if ($effect.id -eq 1026) { 96 } else { 32 }
        if ($p.gpuBytes -gt 128MB -or $p.cpuBytes -gt 16MB -or $p.width -gt 16384 -or $p.height -gt 16384 -or
            $p.raySteps -gt $stepLimit -or $p.iterations -gt $iterationLimit -or $p.particles -gt 65536 -or $p.substeps -gt 4) { throw 'Resource/loop envelope exceeded' }
    }
    if ($effect.ready -and !@($effect.shaders).Count) { throw 'Available effect missing shader implementation' }
    foreach ($shader in $effect.shaders) {
        if ($symbols.ContainsKey($shader.symbol) -or $shader.symbol -notmatch '^\w+$' -or $shader.entry -notmatch '^\w+$' -or $shader.profile -notin @('ps_5_0','vs_5_0','cs_5_0')) { throw 'Shader declaration' }
        $symbols[$shader.symbol] = $true
        $path = Join-Path (Split-Path (Split-Path $InputJson -Parent) -Parent) $shader.file
        if (!(Test-Path -LiteralPath $path)) { throw "Missing shader source: $path" }
    }
    if ($effect.id -ne 1) { continue } # External metadata is read from the script at runtime.
    $lines.Add("inline const Parameter Params_$($effect.key)[] = {")
    foreach ($p in $effect.parameters) {
        $values = @($p.minimum,$p.maximum,$p.step,$p.initial) | ForEach-Object { Float-Literal $_ }
        $lines.Add("{$($p.id),$($p.type),$($p.flags),$($p.unit),$($values -join ','),$($p.enumCount),$(Wide-Literal $p.name)},")
    }
    $lines.Add('};')
}
if ($ids.Count -ne $nativeCount + 1 -or !$keys.ContainsKey('RIBBON')) { throw 'Incomplete identity catalog' }
$lines.Add('inline const Definition GeneratedCatalog[] = {')
foreach ($effect in $catalog.effects) {
    if ($effect.id -ne 1) { continue }
    $flags = 0
    if ($effect.ready) { $flags += 1 }
    if ($effect.stateful) { $flags += 2 }
    $palettes = @($effect.palettes | ForEach-Object { Wide-Literal $_ }) -join ','
    $profiles = @($effect.profiles | ForEach-Object { "{$($_.width),$($_.height),$($_.raySteps),$($_.iterations),$($_.particles),$($_.substeps),$($_.gpuBytes)ull,$($_.cpuBytes)ull}" }) -join ','
    $lines.Add("{$($effect.id),$($effect.family),$($effect.revision),$flags,`"$($effect.key)`",$(Wide-Literal $effect.name),Params_$($effect.key),$(@($effect.parameters).Count),$($effect.paletteParameter),{{$palettes}},{{$profiles}}},")
}
$lines.Add('}; } // namespace zp::effects')
if (!$ValidateOnly) {
    if (!$OutputHeader) { throw 'OutputHeader required' }
    [IO.File]::WriteAllLines($OutputHeader, $lines, [Text.UTF8Encoding]::new($false))
}
Write-Output "PASS: catalog schema ($nativeCount native identities; $(@($catalog.effects | Where-Object ready).Count) currently available including ribbon)"
