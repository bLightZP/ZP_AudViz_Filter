param([Parameter(Mandatory)][string]$Path, [ValidateSet('x86','x64')][string]$Architecture)
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Path))
if ($bytes.Length -lt 64 -or [BitConverter]::ToUInt16($bytes,0) -ne 0x5A4D) { throw 'Invalid DOS header' }
$peOffset = [BitConverter]::ToInt32($bytes,0x3c)
if ($peOffset -lt 0 -or $peOffset + 24 -gt $bytes.Length -or [BitConverter]::ToUInt32($bytes,$peOffset) -ne 0x4550) { throw 'Invalid PE header' }
$machine = [BitConverter]::ToUInt16($bytes,$peOffset+4)
$expected = if ($Architecture -eq 'x86') { 0x14c } else { 0x8664 }
if ($machine -ne $expected) { throw "Wrong PE architecture: $Path" }
Write-Output "Verified $Architecture PE: $Path"
