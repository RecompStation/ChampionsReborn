param([string]$Iso, [switch]$Clean)
$ErrorActionPreference = 'Stop'
if (!$Iso) { $Iso = Get-Content -LiteralPath "$PSScriptRoot\disc.path" -Encoding UTF8 -Raw }
$Iso = (Resolve-Path -LiteralPath $Iso.Trim()).Path
# Reject unsupported sizes before installing tools. port.sh verifies the
# complete SHA-256 and boot executable before translation on both platforms.
$profiles = Get-Content -LiteralPath "$PSScriptRoot\engine\profiles.json" -Raw | ConvertFrom-Json
if ((Get-Item -LiteralPath $Iso).Length -notin $profiles.size) {
    throw "Unknown ISO size. Known editions: $($profiles.label -join ', ')"
}
Set-Location "$PSScriptRoot\engine"
$base = $PSScriptRoot
if ((Split-Path (Split-Path $base) -Leaf) -eq '.updates' -and (Split-Path $base -Leaf) -match '^[a-f0-9]{32}$') {
    $base = Split-Path (Split-Path $base)
}
$tools = Join-Path $base 'engine\tools\portable'
# Check the pinned tool markers before sharing the installation toolchain.
& .\scripts\portable.ps1 -Dir $tools
. "$tools\env.ps1" -Quiet -Keep RTA_FULL_CONTENT,PS2_JOBS,RTA_PCH,RTA_FAST_VU,PS2_SHARED_RUNTIME
$flags = @()
if ($Clean) { $flags += '--clean' }
& "$tools\python\python.exe" -I scripts/rta_build.py $Iso @flags
if (!$LASTEXITCODE) { [IO.File]::WriteAllText("$PSScriptRoot\disc.path",$Iso) }
exit $LASTEXITCODE
