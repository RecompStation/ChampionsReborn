param([string]$Iso)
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
if (!(Test-Path tools\portable\env.ps1)) { & .\scripts\portable.ps1 }
. .\tools\portable\env.ps1 -Quiet
$env:RTA_DIRECT='1'
& bash scripts/port.sh rta ($Iso.Replace('\','/')) --native-only
if (!$LASTEXITCODE) { [IO.File]::WriteAllText("$PSScriptRoot\disc.path",$Iso) }
exit $LASTEXITCODE
