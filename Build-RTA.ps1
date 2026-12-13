param([string]$Iso)
$ErrorActionPreference = 'Stop'
if (!$Iso) { $Iso = Get-Content -LiteralPath "$PSScriptRoot\disc.path" -Encoding UTF8 -Raw }
$Iso = (Resolve-Path -LiteralPath $Iso.Trim()).Path
if ((Get-FileHash -LiteralPath $Iso -Algorithm SHA256).Hash -ne '9303D09AD9DFC9943E74ED67EAEFDE54AEC9E9366F63F39B0F7EF7C0E509EA86') {
    throw 'Unsupported ISO. Use the US v2.00 release of Champions Return to Arms.'
}
Set-Location "$PSScriptRoot\engine"
if (!(Test-Path tools\portable\env.ps1)) { & .\scripts\portable.ps1 }
. .\tools\portable\env.ps1 -Quiet
$env:RTA_DIRECT='1'
& bash scripts/port.sh rta ($Iso.Replace('\','/')) --native-only
if (!$LASTEXITCODE) { [IO.File]::WriteAllText("$PSScriptRoot\disc.path",$Iso) }
exit $LASTEXITCODE
